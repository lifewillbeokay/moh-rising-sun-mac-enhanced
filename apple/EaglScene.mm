// SPDX-License-Identifier: GPL-3.0-or-later
#import <Metal/Metal.h>
#include "EaglMotion.hpp"
#include "EaglTexture.hpp"
#include "EaglShader.hpp"
#include "FreshLook.hpp"
#include "BodyTracking.hpp"
#include "FrozenPose.hpp"
#include <mutex>
#include <unordered_map>
#include <vector>

namespace enhanced::eagl {
// Particle batches, text and immediate draws live only through this
// submission. Keep their bytes in disjoint ranges of the frame slot.
// Rewind only after the GPU has retired every view using that slot.
struct UploadPage {
    static constexpr unsigned Capacity = 2 * 1024 * 1024;
    id<MTLBuffer> buffer;
    unsigned used = 0;

    bool append(id<MTLDevice> device, const Mesh &m, const uint16_t *indices, unsigned count,
                unsigned &vertexOffset, unsigned &indexOffset) {
        const size_t vertices = size_t(m.vertices) * m.src.format.stride();
        const size_t bytes = count * sizeof(uint16_t);
        const size_t size = (vertices + bytes + 15) & ~size_t(15);
        if (size > Capacity - used)
            return false;
        if (!buffer)
            buffer = [device newBufferWithLength:Capacity options:MTLResourceStorageModeShared];
        if (!buffer)
            return false;
        vertexOffset = used;
        indexOffset = used + vertices;
        auto *base = static_cast<uint8_t *>(buffer.contents);
        std::memcpy(base + vertexOffset, m.data(), vertices);
        std::memcpy(base + indexOffset, indices, bytes);
        used += size;
        return true;
    }
};

// One indexed draw per mesh. Restart the winding at every strip. Do not
// join adjacent strips with actual triangles or change transparent ordering.
struct Buffers {
    id<MTLBuffer> vertices, indices;
    unsigned count = 0, vertexOffset = 0, indexOffset = 0;

    const SkinBounds *bounds = nullptr;

    Buffers() = default;
    Buffers(id<MTLDevice> device, const Mesh &m, UploadPage *page) {
        std::array<uint16_t, 3 * MaxVertices> data;
        unsigned base = 0;
        for (unsigned i = 0; i < m.runs; ++i) {
            for (unsigned v = 2; v < m.strips[i].count; ++v) {
                data[count++] = base + v - 2 + (v & 1);
                data[count++] = base + v - 1 - (v & 1);
                data[count++] = base + v;
            }
            base += m.strips[i].count;
        }
        if (page && page->append(device, m, data.data(), count, vertexOffset, indexOffset)) {
            vertices = indices = page->buffer;
            return;
        }
        // Persistent meshes and spillover draws own independent buffers.
        vertices = [device newBufferWithBytes:m.data() length:m.vertices * m.src.format.stride()
                                       options:MTLResourceStorageModeShared];
        indices = [device newBufferWithBytes:data.data() length:count * sizeof(uint16_t)
                                      options:MTLResourceStorageModeShared];
    }
};

// Only the persistent skin upload needs local joint bounds. Keep them
// in its existing allocation, out of transient particles and UI batches.
struct SkinBuffers final : Buffers {
    SkinBounds local;
    SkinBuffers(id<MTLDevice> device, const Mesh &mesh) : Buffers(device, mesh, nullptr), local(mesh) {
        bounds = &local;
    }
};

struct Texture {
    Image image;
    std::vector<uint8_t> tiles, palette;
    id<MTLTexture> data;
    bool matches(const Image &img, texture::Input src) const {
        return image == img && std::ranges::equal(tiles, src.tiles) &&
               std::ranges::equal(palette, src.palette);
    }
    size_t bytes() const { return tiles.size() + palette.size() + data.allocatedSize; }
};

enum class Program { General, Solid, Particle, FogParticle, FlatFog, Count };
constexpr unsigned ProgramCount = static_cast<unsigned>(Program::Count);

// Only immutable Direct recipes cross scene boundaries. This table has
// one device, three sample counts and fixed RGBA8/Depth32 formats. No
// textures, draws or transient render targets survive a new scene here.
enum Recipe : unsigned {
    ClearDepth, ClearPair, ResolvePair, BlendHistory, CopyRGB8, CopyHistory, ExpandView, Materials,
    RecipeCount = Materials + 2 * ProgramCount * 6
};

struct PipelineBank {
    std::mutex mutex;
    id<MTLDevice> owner;
    id<MTLLibrary> library;
    id<MTLRenderPipelineState> states[3][RecipeCount]{};
    PipelineStats stats;

    id<MTLLibrary> source(id<MTLDevice> device, NSError **error) {
        std::lock_guard lock(mutex);
        if (device != owner) {
            for (auto &bucket : states)
                for (auto &pipeline : bucket)
                    pipeline = nil;
            library = nil;
            owner = device;
        }
        if (!library)
            library = [device newLibraryWithSource:[NSString stringWithUTF8String:shader]
                                           options:nil error:error];
        return library;
    }

    id<MTLRenderPipelineState> compile(id<MTLDevice> device, unsigned recipe,
                                       MTLRenderPipelineDescriptor *desc, NSError **error) {
        std::lock_guard lock(mutex);
        auto count = desc.rasterSampleCount;
        if (owner != device || (count != 1 && count != 2 && count != 4) || recipe >= RecipeCount)
            return [device newRenderPipelineStateWithDescriptor:desc error:error];
        auto &state = states[count / 2][recipe];
        if (state) {
            ++stats.hits;
            return state;
        }
        state = [device newRenderPipelineStateWithDescriptor:desc error:error];
        ++stats.builds;
        return state;
    }
};
static PipelineBank &bank() {
    static PipelineBank shared;
    return shared;
}
PipelineStats pipelineStats() {
    std::lock_guard lock(bank().mutex);
    return bank().stats;
}

// These vertices already include the emitter pose. Neither shader writes
// depth or varies with the camera interpolation between the two views.
constexpr bool sharedParticle(Program program) {
    return program == Program::Particle || program == Program::FogParticle || program == Program::FlatFog;
}

// No guest pointers, FIFO state or mutable Mesh objects survive capture.
// A nil pipeline is an ordered depth clear. Resource replacement in the
// same frame leaves the earlier bindings alive until their last submission.
struct Packet {
    std::shared_ptr<const Buffers> mesh;
    id<MTLRenderPipelineState> pipeline, reference;
    id<MTLDepthStencilState> depth;
    id<MTLTexture> images[3];
    id<MTLSamplerState> samplers[3];
    MTLCullMode cull;
    Program program;
    unsigned layers, blend;
    unsigned earlier[3]{}; // Nonzero offsets into the current transient vertex page.
};
struct alignas(256) Parameters { Uniforms value; };
static_assert(sizeof(Parameters) == 1024);
struct Frame {
    std::vector<Packet> packets;
    std::vector<Parameters> parameters;
    void clear() {
        packets.clear();
        parameters.clear();
    }
};

// Only immutable mesh and texture allocations can outlive a submission.
// No pooled dynamic vertices, mutable nodes or game-side resources.
struct Remains {
    struct Strip {
        Packet packet;
        Uniforms world;
        unsigned source, slots;
    };
    struct Body {
        bodies::Key key;
        std::vector<Strip> pose, pending;
        bool failed = false, ready = false, frozen = false;
        size_t bytes = 0;

        bool fits(const Packet &packet) {
            bytes += packet.mesh->vertices.length + packet.mesh->indices.length;
            // All supported skin methods use one layer, often shared by
            // dozens of strips. Charge each distinct texture once per pose.
            if (std::none_of(pending.begin(), pending.end(), [&](const Strip &s) {
                    return s.packet.images[0] == packet.images[0];
                }))
                bytes += packet.images[0].allocatedSize;
            return bytes <= 4 * 1024 * 1024;
        }

        // Bake only once, after unlink. A frozen pose no longer needs one
        // palette per strip. Preserve draw order and every material boundary.
        static bool compatible(const Strip &a, const Strip &b) {
            const auto &p = a.packet, &q = b.packet;
            if (p.pipeline != q.pipeline || p.reference != q.reference || p.depth != q.depth ||
                p.images[0] != q.images[0] || p.samplers[0] != q.samplers[0] || p.cull != q.cull ||
                p.program != q.program || a.world.mask != 4 || a.world.stride != 9)
                return false;
            // The skin shader ignores model. Joint transforms are baked
            // below. All other constants, including lights, must agree.
            auto u = a.world, v = b.world;
            u.model = v.model = {};
            u.actor.rows = v.actor.rows = {};
            return std::memcmp(&u, &v, sizeof(u)) == 0;
        }

        bool bake(size_t begin, size_t end) {
            constexpr size_t stride = 9 * sizeof(uint32_t);
            size_t vertices = 0, indices = 0;
            for (size_t i = begin; i < end; ++i) {
                const auto &src = *pose[i].packet.mesh;
                if (src.vertices.length % stride || src.indices.length != src.count * sizeof(uint16_t))
                    return false;
                vertices += src.vertices.length / stride;
                indices += src.count;
            }
            if (!vertices || vertices > 65536 || !indices)
                return false;
            auto &first = pose[begin];
            auto device = first.packet.mesh->vertices.device;
            auto gpu = std::make_shared<Buffers>();
            gpu->vertices = [device newBufferWithLength:vertices * stride options:MTLResourceStorageModeShared];
            gpu->indices = [device newBufferWithLength:indices * sizeof(uint16_t) options:MTLResourceStorageModeShared];
            if (!gpu->vertices || !gpu->indices)
                return false;
            auto *dst = static_cast<uint32_t *>(gpu->vertices.contents);
            auto *list = static_cast<uint16_t *>(gpu->indices.contents);
            Matrix origin = immediate::Identity;
            origin[3] = key.x;
            origin[7] = key.y;
            origin[11] = key.z;
            unsigned base = 0;
            for (size_t i = begin; i < end; ++i) {
                const auto &src = *pose[i].packet.mesh;
                const auto count = src.vertices.length / stride;
                std::memcpy(dst, src.vertices.contents, src.vertices.length);
                for (size_t j = 0; j < count; ++j, dst += 9) {
                    if (dst[6] >= pose[i].slots)
                        return false;
                    // Work relative to the root to retain subpixel precision.
                    const auto &m = pose[i].world.actor.rows[dst[6]];
                    for (unsigned lane : {0u, 3u}) {
                        float xyz[3];
                        std::memcpy(xyz, dst + lane, sizeof(xyz));
                        for (unsigned row : {0u, 4u, 8u}) {
                            const float t = lane ? 0.f : m[row+3] - origin[row+3];
                            const float x = m[row]*xyz[0] + m[row+1]*xyz[1] + m[row+2]*xyz[2] + t;
                            if (!std::isfinite(x))
                                return false;
                            dst[lane + row/4] = std::bit_cast<uint32_t>(x);
                        }
                    }
                    dst[6] = 0;
                }
                const auto *in = static_cast<const uint16_t *>(src.indices.contents);
                for (unsigned j = 0; j < src.count; ++j) {
                    if (in[j] >= count)
                        return false;
                    *list++ = base + in[j];
                }
                base += count;
            }
            gpu->count = indices;
            first.packet.mesh = std::move(gpu);
            first.world.actor.rows[0] = origin;
            first.slots = 1;
            return true;
        }

        void compact() {
            size_t out = 0;
            for (size_t i = 0; i < pose.size();) {
                auto end = i + 1;
                while (end < pose.size() && compatible(pose[i], pose[end]))
                    ++end;
                // Allocation failure leaves the original strips usable.
                auto keep = end > i + 1 && bake(i, end) ? i + 1 : end;
                for (auto j = i; j < keep; ++j, ++out)
                    if (out != j)
                        pose[out] = std::move(pose[j]);
                i = end;
            }
            pose.resize(out);
        }

        void commit() {
            if (pending.empty() && !failed)
                return;
            // Do not keep a single incomplete pose or a moving death
            // animation. Require two consistent sets of visible strips.
            ready = !failed && !pending.empty() && pending.size() == pose.size();
            for (unsigned i = 0; ready && i < pose.size(); ++i) {
                const auto &a = pose[i], &b = pending[i];
                ready = a.source == b.source && a.slots == b.slots &&
                    frozen::settled(a.world.actor, b.world.actor, b.slots);
            }
            if (failed)
                pending.clear();
            bytes = 0;
            pose.swap(pending);
            pending.clear();
            failed = false;
        }
    };
    bodies::Tracker tracker;
    std::vector<Body> candidates, copies;
    Matrix view{}, inverseView{};
    unsigned tick = 0, visible = 0;
    bool camera = false, allow = false, submitted = false, repeat = false;

    bool world(Bytes bytes) {
        // Read-only memory over the current draw's validated 24 MiB span.
        const play::Memory ram{const_cast<uint8_t *>(bytes.data())};
        const auto first = ram.word(0x802d2a4c);
        if (!play::Memory::contains(first, sizeof(guest::Viewport)) ||
            !ram.word(first + offsetof(guest::Viewport, active)))
            return false;
        if (!camera) {
            if (!transpose(ram, guest::GlobalView, view) ||
                !motion::Camera::rigid(std::bit_cast<motion::Pose>(view)))
                return false;
            inverseView = frozen::inverse(view);
            camera = true;
        }
        return true;
    }

    void retire() {
        std::erase_if(copies, [&](const Body &body) {
            return tracker.state(body.key) != bodies::State::Frozen;
        });
    }

    frozen::Sights sights(const Projection &lens) const {
        frozen::Sights result{};
        for (unsigned i = 0; i < copies.size(); ++i) {
            const auto &k = copies[i].key;
            result[i] = frozen::inspect(view, lens, k.x, k.y, k.z);
        }
        return result;
    }

    // Only make room for a stable, unlinked pose with a current world camera.
    // Keep admission order so equally distant copies have a stable tie-break.
    void admit(const Projection &lens) {
        for (auto it = candidates.begin(); it != candidates.end();) {
            if (!it->frozen) {
                ++it;
                continue;
            }
            auto body = std::move(*it);
            it = candidates.erase(it);
            const auto &k = body.key;
            if (tracker.state(k) != bodies::State::Frozen)
                continue;
            if (copies.size() == frozen::Capacity) {
                const auto incoming = frozen::inspect(view, lens, k.x, k.y, k.z);
                const auto index = frozen::victim(sights(lens), incoming);
                if (index == frozen::Capacity) {
                    tracker.abandon(k);
                    continue;
                }
                tracker.abandon(copies[index].key);
                copies.erase(copies.begin() + index);
            }
            copies.push_back(std::move(body));
        }
    }

    void collect(Bytes ram, const Mesh &mesh, const Draw &draw, const Packet &packet, const Uniforms &p) {
        const auto key = tracker.capture(draw.motionOwner);
        if (!key)
            return;
        if (!world(ram)) {
            tracker.abandon(key);
            return;
        }
        auto it = std::find_if(candidates.begin(), candidates.end(), [&](const Body &b) { return b.key == key; });
        if (it == candidates.end()) {
            // Keep staging bounded separately from confirmed, unlinked copies.
            if (candidates.size() >= 8) {
                tracker.abandon(key);
                return;
            }
            candidates.emplace_back().key = key;
            it = candidates.end() - 1;
        }
        if (it->failed || it->frozen)
            return;
        if (it->pending.size() >= 96 || !mesh.slots || mesh.slots > skin::Slots ||
            !draw.writeDepth || draw.blend || packet.mesh->vertexOffset || packet.mesh->indexOffset ||
            packet.layers != 1 || !it->fits(packet)) {
            it->failed = true;
            return;
        }
        it->pending.push_back({packet, p, mesh.src.address, mesh.slots});
        frozen::transform(it->pending.back().world.actor, inverseView, mesh.slots);
    }
};

struct Scene {
    std::shared_ptr<Remains> remains;
    ~Scene() {
        if (encoder)
            [encoder endEncoding];
    }
    Surface size;
    SampleOffsets offsets{};
    CompareLevel compare;
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLLibrary> library;
    id<MTLTexture> color, depth, output;
    id<MTLTexture> spares[3]{};
    id<MTLCommandBuffer> command;
    id<MTLRenderCommandEncoder> encoder;
    id<MTLRenderPipelineState> pipelines[ProgramCount][6]{};
    struct Pair {
        id<MTLTexture> color, depth;
        id<MTLRenderPipelineState> clear, resolve;
        id<MTLRenderPipelineState> pipelines[ProgramCount][6]{};
        MTLSamplePosition positions[4]{};
        bool attempted = false, ready = false;
    } pair;
    bool shared[3]{};
    struct Fitted {
        id<MTLRenderPipelineState> expand;
        id<MTLTexture> color, depth, resolve;
    } fitted;
    unsigned fittedWidth[3]{};
    Supersampling::Step step[3]{};
    Native60Raster nativeRaster;
    Native60Raster::Sample rasterSamples[3]{};
    Frame frame;
    ViewHistory motion;
    FreshLook look;
    bool verifyViews = false;
    id<MTLTexture> views[3][motion::MaxExtra]{};
    unsigned counts[3]{};
    id<MTLTexture> history;
    id<MTLRenderPipelineState> blendHistory, copyHistory, depthClear;
    Blur previous{}, blur{};
    bool recording = false;
    id<MTLDepthStencilState> depths[16]{};
    int filtering = 0;
    id<MTLSamplerState> samplers[3][3][3][3][5]{};
    std::unordered_map<uint32_t, Texture> textures;
    size_t resident = 0;
    SceneStats stats;
    Output kind = Output::Readback;
    // The queue serializes draws against the same private attachments.
    // A published image stays readable for diagnostics through the next
    // BeginFrame. Only the VI cache may recycle its backing allocation.
    id<MTLTexture> published;
    unsigned publishedSlot = 0;
    id<MTLCommandBuffer> pending[3]{};
    id<MTLTexture> delayed[3]{};
    bool exchanged[3]{};
    id<MTLBuffer> constants[3]{};
    UploadPage uploads[3]{};
    unsigned next = 0;
    Completions completions;
    unsigned latestSlot() const { return (next + std::size(pending) - 1) % std::size(pending); }
    void retire(unsigned i) {
        auto buffer = pending[i];
        if (!buffer)
            return;
        [buffer waitUntilCompleted];
        pending[i] = nil;
        delayed[i] = nil;
        const bool sent = std::exchange(exchanged[i], false);
        if (buffer.status != MTLCommandBufferStatusCompleted) {
            ++completions.failed;
            return;
        }
        ++completions.completed;
        completions.published += sent;
        const double start = buffer.GPUStartTime, end = buffer.GPUEndTime;
        if (start > 0 && end > start && end - start < 1000) {
            const auto us = static_cast<unsigned>(std::round((end - start) * 1e6));
            ++completions.timed;
            if (rasterSamples[i].generation) {
                nativeRaster.completed(us, rasterSamples[i], size.width);
            } else {
                motion.sampling.completed(us, counts[i], step[i],
                                          fittedWidth[i] ? fittedWidth[i] : size.width, size.width);
                motion.timing(us, counts[i], shared[i]);
            }
            completions.totalUs += us;
            completions.peakUs = std::max(completions.peakUs, us);
            completions.overBudget += end - start > 1. / 60;
        }
    }
    // The material can omit its normal stream. Track the last normal
    // supplied by EAGL, independently of the reference vertex loader.
    std::array<float, 4> lastNormal{};
    std::vector<uint32_t> scratch;

    id<MTLTexture> upload(const Image &img, Bytes ram) {
        const auto src = texture::source(img, ram);
        if (!src)
            return nil;
        auto it = textures.find(img.address);
        if (it != textures.end() && it->second.matches(img, src)) {
            ++stats.hits;
            return it->second.data;
        }

        // Never overwrite an image in flight. The command buffer retains
        // earlier bindings, even for two uploads to the same address.
        auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                width:img.width height:img.height mipmapped:NO];
        desc.mipmapLevelCount = img.levels;
        desc.storageMode = MTLStorageModeShared;
        desc.usage = MTLTextureUsageShaderRead;
        auto data = [device newTextureWithDescriptor:desc];
        if (!data)
            return nil;
        unsigned offset = 0;
        for (unsigned i = 0; i < img.levels; ++i) {
            const auto l = texture::level(img, i);
            scratch.resize(l.paddedWidth * l.paddedHeight);
            if (!texture::decode(img, i, src, scratch))
                return nil;
            if (compare) {
                ++stats.comparisons;
                const Bytes bytes{reinterpret_cast<const uint8_t *>(scratch.data()), scratch.size() * 4};
                if (!compare(img, i, src.tiles.subspan(offset, l.bytes()), src.palette, bytes))
                    ++stats.differences;
            }
            [data replaceRegion:MTLRegionMake2D(0, 0, l.width, l.height) mipmapLevel:i
                      withBytes:scratch.data() bytesPerRow:l.paddedWidth * 4];
            offset += l.bytes();
            ++stats.levels;
        }
        if (it != textures.end()) {
            resident -= it->second.bytes();
            textures.erase(it);
        }
        Texture entry{img, {src.tiles.begin(), src.tiles.end()},
                      {src.palette.begin(), src.palette.end()}, data};
        if (resident + entry.bytes() > 64 * 1024 * 1024) {
            textures.clear();
            resident = 0;
        }
        resident += entry.bytes();
        textures.emplace(img.address, std::move(entry));
        ++stats.uploads;
        return data;
    }

    id<MTLSamplerState> sampler(const Sampler &s) {
        if (s.u > 2 || s.v > 2 || !s.filter || s.filter > 3 || s.mip > 2)
            return nil;
        auto &entry = samplers[s.u][s.v][s.filter - 1][s.mip][filtering];
        if (!entry) {
            constexpr MTLSamplerAddressMode wrap[] = {MTLSamplerAddressModeClampToEdge,
                MTLSamplerAddressModeRepeat, MTLSamplerAddressModeMirrorRepeat};
            auto desc = [MTLSamplerDescriptor new];
            desc.sAddressMode = wrap[s.u];
            desc.tAddressMode = wrap[s.v];
            desc.minFilter = desc.magFilter = s.filter == 1 ? MTLSamplerMinMagFilterNearest
                                                           : MTLSamplerMinMagFilterLinear;
            desc.mipFilter = s.mip == 0 ? MTLSamplerMipFilterNotMipmapped :
                             s.mip == 1 ? MTLSamplerMipFilterNearest : MTLSamplerMipFilterLinear;
            desc.maxAnisotropy = s.anisotropy(filtering);
            entry = [device newSamplerStateWithDescriptor:desc];
            if (entry && play::session && play::session->testing && std::getenv("RISING_SUN_FILTER_TEST")) {
                const auto cache = pipelineStats();
                std::fprintf(stderr, "[sampler-stats] mip=%u filter=%u af=%lu builds=%u hits=%u\n",
                             s.mip, s.filter, (unsigned long)desc.maxAnisotropy, cache.builds, cache.hits);
            }
        }
        return entry;
    }

    id<MTLRenderPipelineState> material(unsigned blend, Program program = Program::General,
                                        bool paired = false) {
        if (blend >= std::size(pipelines[0]))
            return nil;
        auto &bank = paired ? pair.pipelines : pipelines;
        auto &entry = bank[static_cast<unsigned>(program)][blend];
        if (!entry) {
            auto p = [MTLRenderPipelineDescriptor new];
            NSString *vertex = program == Program::Particle ? @"particleTransform" : @"transform";
            p.vertexFunction = [library newFunctionWithName:vertex];
            NSString *function = program == Program::Particle ? @"particleRGB" :
                                 program == Program::FlatFog ? @"flatFog" :
                                 program == Program::FogParticle ? @"fogParticle" :
                                 program == Program::Solid ? @"solid" : @"shade";
            if (paired && !sharedParticle(program))
                function = program == Program::Solid ? @"pairedSolid" : @"pairedShade";
            p.fragmentFunction = [library newFunctionWithName:function];
            p.rasterSampleCount = paired ? 4 : size.samples;
            p.depthAttachmentPixelFormat = depth.pixelFormat;
            auto c = p.colorAttachments[0];
            c.pixelFormat = output.pixelFormat;
            c.blendingEnabled = blend != 0;
            if (blend) {
                c.sourceRGBBlendFactor = blend == 5 ? MTLBlendFactorOne :
                    blend == 4 ? MTLBlendFactorDestinationColor : MTLBlendFactorSourceAlpha;
                c.destinationRGBBlendFactor = blend == 1 ? MTLBlendFactorOneMinusSourceAlpha :
                    blend == 2 || blend == 5 ? MTLBlendFactorOne : MTLBlendFactorZero;
                if (blend == 5)
                    c.rgbBlendOperation = MTLBlendOperationReverseSubtract;
            }
            NSError *error = nil;
            const auto recipe = Materials + (unsigned(program) + paired * ProgramCount) * 6 + blend;
            entry = eagl::bank().compile(device, recipe, p, &error);
            if (!entry)
                NSLog(@"EAGL pipeline %@", error);
        }
        return entry;
    }

    id<MTLDepthStencilState> depthState(unsigned test, bool write) {
        // EAGL near is -1, far is 0. Negating Z reverses the comparison.
        constexpr MTLCompareFunction functions[]{
            MTLCompareFunctionNever, MTLCompareFunctionGreater, MTLCompareFunctionEqual,
            MTLCompareFunctionGreaterEqual, MTLCompareFunctionLess, MTLCompareFunctionNotEqual,
            MTLCompareFunctionLessEqual, MTLCompareFunctionAlways};
        if (test >= std::size(functions))
            return nil;
        auto &entry = depths[test + 8 * write];
        if (!entry) {
            auto desc = [MTLDepthStencilDescriptor new];
            desc.depthCompareFunction = functions[test];
            desc.depthWriteEnabled = write;
            entry = [device newDepthStencilStateWithDescriptor:desc];
        }
        return entry;
    }

    id<MTLTexture> target(MTLPixelFormat format, unsigned samples, MTLStorageMode storage,
                          bool array = false, Surface extent = {}) {
        if (!extent.width)
            extent = size;
        auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                  width:extent.width height:extent.height mipmapped:NO];
        d.storageMode = storage;
        d.usage = MTLTextureUsageRenderTarget;
        if ((samples == 1 || storage == MTLStorageModePrivate) && format == MTLPixelFormatRGBA8Unorm)
            d.usage |= MTLTextureUsageShaderRead;
        d.sampleCount = samples;
        d.textureType = samples > 1 ? MTLTextureType2DMultisample :
                        array ? MTLTextureType2DArray : MTLTextureType2D;
        return [device newTextureWithDescriptor:d];
    }
};

void swapBodies(Scene &s, std::shared_ptr<Remains> &parked) {
    s.remains.swap(parked);
}

void bodyEvent(Scene &s, unsigned pc, unsigned lr, unsigned node) {
    if (s.remains)
        bodyEvent(*s.remains, pc, lr, node);
}

void bodyEvent(Remains &r, unsigned pc, unsigned lr, unsigned node) {
    auto &tracker = r.tracker;
    if (pc == BodyRemove)
        tracker.mark(node);
    else if (pc == BodyUnlink)
        tracker.unlink(node);
    else if (pc == BodyVolume && lr == 0x800c4d9c)
        tracker.reset();
    else if (pc == BodyVolume && lr == 0x800c5c60)
        tracker.insert(node);
    else if (pc == BodyVolume || pc == BodyDestroy)
        tracker.evict(node);
}

void bodyFrame(Scene &s, play::Memory ram, unsigned tick) {
    if (!persistentBodies() || s.kind != Output::Private)
        return;
    if (!s.remains)
        s.remains = std::make_shared<Remains>();
    auto &r = *s.remains;
    const auto player = ram.player();
    r.allow = player && !ram.letterboxed(player) && !ram.inMenu() &&
              !ram.word(layout::player::Multiplayer) && !ram.word(layout::player::Coop);
    // The same update can render twice, including across a pause.
    // Only one strip set may contribute to the next stability check.
    r.repeat = r.tick == tick;
    if (r.repeat)
        return;
    r.tick = tick;
    r.tracker.begin(ram, tick, play::session && play::session->native60Active);
    r.retire();
    std::erase_if(r.candidates, [&](Remains::Body &body) {
        const auto state = r.tracker.state(body.key);
        if (state == bodies::State::Invalid)
            return true;
        if (!body.frozen) {
            if (!body.pending.empty() && (s.stats.skipped || s.stats.immediateMisses))
                body.failed = true;
            body.commit();
            if (state == bodies::State::Frozen) {
                if (!body.ready) {
                    r.tracker.abandon(body.key);
                    return true;
                }
                const auto before = body.pose.size();
                body.compact();
                if (play::session && play::session->profiling)
                    std::fprintf(stderr, "[body-pose] strips=%zu draws=%zu\n", before, body.pose.size());
                body.frozen = true;
            }
        }
        return false;
    });
    if (play::session && play::session->profiling && tick % 30 == 0) {
        auto &c = r.tracker.stats;
        std::fprintf(stderr, "[bodies] tick=%u deaths=%u settled=%u unsupported=%u captured=%u marks=%u "
                     "unlinked=%u cached=%zu frozen=%zu visible=%u\n", tick, c.deaths, c.settled,
                     c.missedArea, c.captures, c.marks, c.handoffs,
                     r.copies.size() + r.candidates.size(), r.copies.size(), r.visible);
    }
}

// Insert once into the opaque world pass, before transparent effects.
// Indexing happens as packets are appended so all later indices stay valid.
static void drawBodies(Scene &s, const Draw &draw, const Uniforms &p, Bytes ram) {
    auto &r = *s.remains;
    if (r.submitted || (r.copies.empty() && r.candidates.empty()) || !r.allow || draw.orthographic ||
        !draw.writeDepth || draw.blend || !frozen::validLens(draw.projection) || !r.world(ram))
        return;
    r.submitted = true;
    // An area can unload between the logical update and the first world draw.
    r.retire();
    r.admit(draw.projection);
    const auto selected = frozen::nearest(r.sights(draw.projection));
    for (unsigned i = 0; i < r.copies.size(); ++i) {
        if (!selected[i])
            continue;
        const auto &body = r.copies[i];
        ++r.visible;
        for (const auto &strip : body.pose) {
            const unsigned index = s.frame.parameters.size();
            ++s.stats.frozenDraws;
            s.frame.packets.push_back(strip.packet);
            auto &out = s.frame.parameters.emplace_back().value;
            out = strip.world;
            std::copy_n(p.projection, 8, out.projection);
            frozen::transform(out.actor, r.view, strip.slots);
            s.look.record(index, draw, ram);
            const auto &c = s.motion.history.camera;
            if (s.motion.limit && c.known) {
                const auto previous = std::bit_cast<Matrix>(c.previous);
                if (previous != r.view)
                    for (unsigned i = 0; i < strip.slots; ++i)
                        s.motion.moves.push_back({index, i, frozen::compose(previous, strip.world.actor.rows[i])});
            }
        }
    }
}


std::shared_ptr<Scene> makeScene(Surface size, CompareLevel compare, Output output) {
    @autoreleasepool {
        auto scene = std::make_shared<Scene>();
        auto &s = *scene;
        s.size = size;
        s.compare = compare;
        s.device = MTLCreateSystemDefaultDevice();
        if (!size.width || !size.height || size.width > 8192 || size.height > 8192 ||
            ![s.device supportsTextureSampleCount:size.samples])
            return {};
        // Query the real view's sample pattern once. The paired pass
        // duplicates these positions, even though it stores four samples.
        if (size.samples == 2 || size.samples == 4) {
            MTLSamplePosition positions[4];
            [s.device getDefaultSamplePositions:positions count:size.samples];
            for (unsigned i = 0; i < size.samples; ++i) {
                s.offsets.x[i] = positions[i].x - .5f;
                s.offsets.y[i] = positions[i].y - .5f;
            }
        }
        s.queue = [s.device newCommandQueue];
        NSError *error = nil;
        s.library = bank().source(s.device, &error);
        if (!s.library) {
            NSLog(@"EAGL shader %@", error);
            return {};
        }
        s.kind = output;
        s.output = s.target(MTLPixelFormatRGBA8Unorm, 1,
                            output == Output::Private ? MTLStorageModePrivate : MTLStorageModeShared);
        // Keep the MSAA surface local to a single render pass on Apple
        // GPUs. The full-screen triangle has Z = 0 and no color writes.
        // Comparison replays keep a backed attachment for the split pass.
        auto clear = [MTLRenderPipelineDescriptor new];
        clear.vertexFunction = [s.library newFunctionWithName:@"screenTriangle"];
        clear.rasterSampleCount = size.samples;
        clear.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        clear.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        clear.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
        if (clear.vertexFunction && s.depthState(7, true))
            s.depthClear = bank().compile(s.device, ClearDepth, clear, nullptr);
        const bool transient = output == Output::Private && s.depthClear &&
                               [s.device supportsFamily:MTLGPUFamilyApple1];
        const auto storage = transient ? MTLStorageModeMemoryless : MTLStorageModePrivate;
        if (size.samples > 1)
            s.color = s.target(MTLPixelFormatRGBA8Unorm, size.samples, storage);
        s.depth = s.target(MTLPixelFormatDepth32Float, size.samples, storage);
        if (!s.queue || (size.samples > 1 && !s.color) || !s.depth || !s.output || !s.material(0))
            return {};
        return scene;
    }
}

// The presentation shader expects a one-layer array. Native history
// sampling and MSAA resolves use a 2D view of that same allocation.
static bool usableOutput(Scene &s, id<MTLTexture> array) {
    constexpr auto usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    if (!array || array.device != s.device || array.textureType != MTLTextureType2DArray ||
        array.pixelFormat != MTLPixelFormatRGBA8Unorm || array.storageMode != MTLStorageModePrivate ||
        array.width != s.size.width || array.height != s.size.height || array.arrayLength != 1 ||
        array.mipmapLevelCount != 1 || array.sampleCount != 1 || (array.usage & usage) != usage ||
        array.parentTexture || array == s.output.parentTexture)
        return false;
    for (auto view : s.delayed)
        if (view && array == view.parentTexture)
            return false;
    return true;
}

static id<MTLTexture> resolveView(Scene &s, id<MTLTexture> array) {
    if (!usableOutput(s, array))
        return nil;
    return [array newTextureViewWithPixelFormat:array.pixelFormat textureType:MTLTextureType2D
                  levels:NSMakeRange(0, 1) slices:NSMakeRange(0, 1)];
}

bool attachQueue(Scene &s, void *queue) {
    auto q = (__bridge id<MTLCommandQueue>)queue;
    if (!q || q.device != s.device || s.kind != Output::Private || s.recording ||
        s.completions.completed || s.completions.failed)
        return false;
    for (auto command : s.pending)
        if (command)
            return false;
    @autoreleasepool {
        auto array = s.target(MTLPixelFormatRGBA8Unorm, 1, MTLStorageModePrivate, true);
        auto view = resolveView(s, array);
        if (!view)
            return false;
        s.queue = q;
        s.output = view;
        return true;
    }
}

static id<MTLTexture> nextResolve(Scene &s, bool &reused) {
    for (auto &spare : s.spares) {
        if (!spare)
            continue;
        auto view = resolveView(s, spare);
        if (view) {
            spare = nil;
            reused = true;
        }
        return view;
    }
    return resolveView(s, s.target(MTLPixelFormatRGBA8Unorm, 1, MTLStorageModePrivate, true));
}

// A pause can switch from one retrace to two while a display copy is
// still queued. Keep the previous resolve in its own in-flight slot
// before the following draw writes to the same target.
static bool preserveOutput(Scene &s) {
    const auto last = s.latestSlot();
    if (!s.pending[last] || s.exchanged[last] || !s.output.parentTexture)
        return false;
    bool reused = false;
    auto view = nextResolve(s, reused);
    if (!view)
        return false;
    s.delayed[last] = s.output;
    s.output = view;
    return true;
}

// Present in submission order even when two EndFrame calls precede
// the first display copy. Only the newest image still needs a swap.
static void *publishOutput(Scene &s, id<MTLTexture> replacement, bool &reused) {
    @autoreleasepool {
        const auto last = s.latestSlot();
        if (!s.pending[last] || s.exchanged[last] || !s.output.parentTexture)
            return nullptr;
        auto slot = s.next;
        while (slot != last && !s.delayed[slot])
            slot = (slot + 1) % std::size(s.pending);
        if (slot == last) {
            auto view = replacement ?: nextResolve(s, reused);
            if (!view)
                return nullptr;
            s.published = s.output;
            s.output = view;
        } else {
            s.published = s.delayed[slot];
            s.delayed[slot] = nil;
        }
        s.publishedSlot = slot;
        s.exchanged[slot] = true;
        return (__bridge void *)s.published.parentTexture;
    }
}

void *exchangeOutput(Scene &s, void *spare) {
    bool reused = false;
    auto view = resolveView(s, (__bridge id<MTLTexture>)spare);
    return view ? publishOutput(s, view, reused) : nullptr;
}

// The VI and compatibility cache can keep a frame past a ring wrap.
// Return it only on final release. Bound storage even after a long stall.
bool recycleOutput(Scene &s, void *image) {
    auto array = (__bridge id<MTLTexture>)image;
    if (!usableOutput(s, array))
        return false;
    for (auto spare : s.spares)
        if (array == spare)
            return false;
    for (auto &spare : s.spares)
        if (!spare) {
            spare = array;
            return true;
        }
    return false;
}

void *rotateOutput(Scene &s, bool &reused) {
    reused = false;
    return publishOutput(s, nil, reused);
}

// Keep intermediate views paired with the image just handed to VI.
void *intermediate(Scene &s, unsigned index) {
    const auto last = s.published ? s.publishedSlot : s.latestSlot();
    if (!s.pending[last] || index >= s.counts[last])
        return nullptr;
    return (__bridge void *)s.views[last][index];
}

static bool passWithFreshDepth(Scene &s, MTLLoadAction action, id<MTLTexture> output, bool last) {
    @autoreleasepool {
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        auto c = pass.colorAttachments[0];
        const bool fitted = s.fittedWidth[s.next];
        if (fitted)
            output = s.fitted.resolve;
        c.texture = s.size.samples > 1 ? (fitted ? s.fitted.color : s.color) : output;
        c.clearColor = MTLClearColorMake(0, 0, 0, 0);
        c.loadAction = action;
        // Metal forbids a plain store with an attached resolve texture.
        // Only the final pass can resolve the multisampled color.
        const bool resolve = last && s.size.samples > 1;
        c.storeAction = resolve ? MTLStoreActionMultisampleResolve : MTLStoreActionStore;
        if (resolve)
            c.resolveTexture = output;
        pass.depthAttachment.texture = fitted ? s.fitted.depth : s.depth;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.clearDepth = 0;
        pass.depthAttachment.storeAction = MTLStoreActionDontCare;
        s.encoder = [s.command renderCommandEncoderWithDescriptor:pass];
        return s.encoder != nil;
    }
}

bool begin(Scene &s, unsigned tick, unsigned hz, bool verifyViews) {
    if (s.recording)
        return false;
    s.frame.clear();
    if (s.remains) {
        s.remains->camera = s.remains->submitted = false;
        s.remains->visible = 0;
    }
    // Capture the requested filtering once on the game thread. No AppKit
    // or session access on the asynchronous preparation worker.
    s.filtering = play::session ? std::clamp(play::session->anisotropy.load(), 0, 4) : 0;
    s.retire(s.next);
    s.uploads[s.next].used = 0;
    s.verifyViews = verifyViews && s.kind == Output::Private;
    const auto *session = play::session;
    const bool native60 = !hz && !s.verifyViews && s.kind == Output::Private && session &&
                          session->native60Active && session->presentation == motion::Direct;
    s.nativeRaster.start(native60 ? tick : 0, native60 ? session->motionEpoch.load() : 0, s.size.width);
    s.motion.start(tick, s.kind == Output::Private ? hz : 0);
    s.look.begin(s.motion.limit && !s.verifyViews);
    s.recording = true;
    s.stats = {};
    s.blur = {};
    s.lastNormal = {};
    return true;
}

bool clearDepth(Scene &s) {
    if (!s.recording)
        return false;
    if (s.stats.draws) {
        s.frame.packets.emplace_back();
        ++s.stats.clears;
    }
    return true;
}

static id<MTLRenderPipelineState> historyPipeline(Scene &s, bool blend) {
    auto p = [MTLRenderPipelineDescriptor new];
    p.vertexFunction = [s.library newFunctionWithName:@"screenTriangle"];
    NSString *copy = s.size.trueColor ? @"historyCopyRGB8" : @"historyCopy";
    p.fragmentFunction = [s.library newFunctionWithName:blend ? @"historyBlend" : copy];
    auto c = p.colorAttachments[0];
    c.pixelFormat = s.output.pixelFormat;
    if (blend) {
        p.rasterSampleCount = s.size.samples;
        p.depthAttachmentPixelFormat = s.depth.pixelFormat;
        c.blendingEnabled = true;
        c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }
    return bank().compile(s.device, blend ? BlendHistory : s.size.trueColor ? CopyRGB8 : CopyHistory, p, nullptr);
}

// Two real 2x sample patterns share one render pass. Depth testing,
// blending and writes remain independent for all four samples. Only the
// immutable billboards use the same clip coordinates and one invocation
// of the particle shader for both views.
static bool preparePair(Scene &s) {
    auto &pair = s.pair;
    if (std::exchange(pair.attempted, true))
        return pair.ready;
    if (s.kind != Output::Private || s.size.samples != 2 || !s.depthClear ||
        ![s.device supportsFamily:MTLGPUFamilyApple1] ||
        !s.device.programmableSamplePositionsSupported || ![s.device supportsTextureSampleCount:4])
        return false;
    [s.device getDefaultSamplePositions:pair.positions count:2];
    pair.positions[2] = pair.positions[0];
    pair.positions[3] = pair.positions[1];
    const auto color = MTLPixelFormatRGBA8Unorm;
    auto pass = [MTLRenderPipelineDescriptor new];
    pass.vertexFunction = [s.library newFunctionWithName:@"screenTriangle"];
    pass.rasterSampleCount = 4;
    pass.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    pass.colorAttachments[0].pixelFormat = color;
    pass.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
    pair.clear = bank().compile(s.device, ClearPair, pass, nullptr);
    auto resolve = [MTLRenderPipelineDescriptor new];
    resolve.vertexFunction = pass.vertexFunction;
    resolve.fragmentFunction = [s.library newFunctionWithName:@"resolvePair"];
    resolve.colorAttachments[0].pixelFormat = color;
    resolve.colorAttachments[1].pixelFormat = color;
    pair.resolve = bank().compile(s.device, ResolvePair, resolve, nullptr);
    if (!pair.clear || !pair.resolve)
        return false;
    for (unsigned blend = 0; blend < std::size(pair.pipelines[0]); ++blend) {
        if (!s.material(blend, Program::General, true) || !s.material(blend, Program::Solid, true) ||
            ((blend == 1 || blend == 2) && (!s.material(blend, Program::Particle, true) ||
                                          !s.material(blend, Program::FlatFog, true) ||
                                          !s.material(blend, Program::FogParticle, true))))
            return false;
    }
    pair.color = s.target(color, 4, MTLStorageModePrivate);
    pair.depth = s.target(MTLPixelFormatDepth32Float, 4, MTLStorageModeMemoryless);
    pair.ready = pair.color && pair.depth;
    return pair.ready;
}

// A cold library build can span several video updates. This function
// only touches its own Metal resources and can run before the CPU
// thread attaches the presentation queue. No guest state crosses threads.
std::shared_ptr<Scene> prepareDisplay(Surface size) {
    @autoreleasepool {
        auto scene = makeScene(size, nullptr, Output::Private);
        if (!scene)
            return {};
        for (unsigned blend = 0; blend < std::size(scene->pipelines[0]); ++blend) {
            if (!scene->material(blend) || !scene->material(blend, Program::Solid))
                return {};
            if ((blend == 1 || blend == 2) && (!scene->material(blend, Program::Particle) ||
                                              !scene->material(blend, Program::FlatFog) ||
                                              !scene->material(blend, Program::FogParticle)))
                return {};
        }
        preparePair(*scene);
        auto pass = [MTLRenderPipelineDescriptor new];
        pass.vertexFunction = [scene->library newFunctionWithName:@"screenTriangle"];
        pass.fragmentFunction = [scene->library newFunctionWithName:@"expandView"];
        pass.colorAttachments[0].pixelFormat = scene->output.pixelFormat;
        scene->fitted.expand = bank().compile(scene->device, ExpandView, pass, nullptr);
        scene->blendHistory = historyPipeline(*scene, true);
        scene->copyHistory = historyPipeline(*scene, false);
        if (!scene->blendHistory || !scene->copyHistory)
            return {};
        return scene;
    }
}

bool setBlur(Scene &s, Blur blur) {
    @autoreleasepool {
        if (!s.recording || s.kind != Output::Private || blur.alpha > 224 || s.blur.texture)
            return false;
        if (!blur.texture)
            return !blur.alpha;
        if (!s.copyHistory)
            s.copyHistory = historyPipeline(s, false);
        if (!s.blendHistory)
            s.blendHistory = historyPipeline(s, true);
        if (!s.blendHistory || !s.copyHistory || !s.depthState(7, false))
            return false;
        const unsigned w = std::max(1u, s.size.width >> blur.half);
        const unsigned h = std::max(1u, s.size.height >> blur.half);
        if (!s.history || s.history.width != w || s.history.height != h) {
            auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:s.output.pixelFormat
                                             width:w height:h mipmapped:NO];
            desc.storageMode = MTLStorageModePrivate;
            desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            s.history = [s.device newTextureWithDescriptor:desc];
            if (!s.history)
                return false;
            s.previous = {};
        }
        // A save restore creates a new Scene. Also seed again on a change
        // of target, even if the new guest texture has the same dimensions.
        s.stats.historyBlends = blur.alpha && s.previous.texture == blur.texture &&
                                s.previous.half == blur.half && s.previous.pixels == blur.pixels;
        s.stats.historyCopies = 1;
        s.blur = blur;
        return true;
    }
}

void rejectImmediate(Scene &s) { ++s.stats.immediateMisses; }

// ParticleBatch writes one RGBA tint per billboard. A mixed strip
// cannot be culled per vertex, as that would clip a visible triangle.
static bool flatBillboards(const Mesh &mesh) {
    if (mesh.vertices != 4 * mesh.runs)
        return false;
    const auto stride = mesh.src.format.stride();
    for (unsigned i = 0; i < mesh.runs; ++i) {
        if (mesh.strips[i].count != 4)
            return false;
        const auto *color = mesh.data() + 4 * i * stride + 24;
        for (unsigned j = 0; j < 4; ++j) {
            const auto *corner = color + j * stride;
            if (j && std::memcmp(color, corner, 4))
                return false;
            // Perspective interpolation within a clipped triangle stays
            // inside its UV bounds. Even a 1024-wide image at 7 fractional
            // bits leaves ample room before signed 24-bit wrap.
            float uv[2];
            std::memcpy(uv, corner + 4, sizeof(uv));
            if (!(std::abs(uv[0]) <= 32 && std::abs(uv[1]) <= 32))
                return false;
        }
    }
    return true;
}

// The two triangles of a screen sprite can share a sample position
// only when they agree on the affine map across their diagonal.
static bool affineSprite(const Mesh &mesh, const Draw &draw) {
    if (!draw.orthographic || draw.method != immediate::Textured || draw.count != 1 ||
        draw.layers[0].uv != immediate::Identity || mesh.vertices != 4 || !flatBillboards(mesh))
        return false;
    // Strip corners 1 and 2 form the shared edge. The two diagonals
    // must have the same midpoint in both position and texture space.
    const auto stride = mesh.src.format.stride();
    for (unsigned offset : {0u, 4u, 8u, 28u, 32u}) {
        float v[4];
        for (unsigned i = 0; i < 4; ++i)
            std::memcpy(&v[i], mesh.data() + i * stride + offset, sizeof(float));
        if (double(v[0]) + v[3] != double(v[1]) + v[2])
            return false;
    }
    return true;
}

bool encode(Scene &s, Mesh &mesh, const Draw &draw, Bytes ram, const Skeleton *skin,
            const PointLights *points) {
    @autoreleasepool {
        ++s.stats.skipped;
        const bool litColor = draw.method == immediate::MshColor && draw.block == 4;
        const bool environment = draw.method == WorldEnvironment;
        const bool litTexture = draw.block == 4 && !cameraFade(draw.method) && mesh.src.format.signedPosition &&
                                !mesh.src.format.skinned && !mesh.src.format.colorOnly();
        if (!s.recording || !mesh.storage || !mesh.runs || !mesh.strips ||
            bool(points) != pointMaterial(draw) || (points && (points->count > 4 || skin)) ||
            bool(skin) != (mesh.src.format.skinned || litColor || litTexture) || draw.count > 3 ||
            (environment && draw.count != 2) ||
            draw.count + 3 != mesh.src.format.fields + environment || draw.cull > 2)
            return false;
        const bool emitter = draw.method == ParticleVertex && draw.count == 1 &&
                             !draw.testAlpha && !draw.writeDepth && !draw.specialLayer &&
                             (draw.blend == 1 || draw.blend == 2) && !draw.orthographic && !skin;
        const bool flat = emitter && s.kind != Output::Readback && draw.layers[0].uv == immediate::Identity &&
                          flatBillboards(mesh);
        const bool fast = flat && !draw.fog && !(draw.fogEnd > draw.fogStart);
        const auto program = !draw.count ? Program::Solid : fast ? Program::Particle :
                             flat && draw.fog ? Program::FlatFog :
                             emitter && draw.fog ? Program::FogParticle : Program::General;
        auto pipeline = s.material(draw.blend, program);
        auto reference = pipeline;
        if (s.kind == Output::CompareRGB && (fast || program == Program::FlatFog))
            reference = s.material(draw.blend, fast ? Program::General : Program::FogParticle);
        auto depth = s.depthState(draw.depth, draw.writeDepth);
        if (!pipeline || !reference || !depth)
            return false;
        Uniforms p{};
        p.model = draw.model;
        std::copy(draw.projection.begin(), draw.projection.end(), p.projection);
        // GX samples at 7/12 and Metal at 1/2. Express that difference in
        // clip space for this render target, with Y inverted by the viewport.
        constexpr float offset = 2.f * (7.f / 12.f - .5f);
        p.projection[6] = offset / s.size.width;
        p.projection[7] = -offset / s.size.height;
        p.stride = mesh.src.format.stride() / 4;
        p.layers = draw.count;
        p.mask = draw.specialLayer;
        if (draw.method == ParticleVertex)
            p.mask |= 8;
        // Both cases use four ordered corners and identity UVs.
        // The comparison pass receives the same sample positions.
        if ((fast && draw.blend == 2) || (s.size.samples > 1 && affineSprite(mesh, draw))) {
            p.mask |= 512;
            p.offsets = s.offsets;
        }
        if (draw.orthographic)
            p.mask |= 16;
        if (draw.method == immediate::Font || draw.method == immediate::Gouraud ||
            draw.method == immediate::Textured || draw.method == immediate::ParticleGeometry)
            p.mask |= 32;
        if (skin) {
            p.mask |= litColor ? 64 : litTexture ? 128 : 4;
            p.actor = *skin;
        }
        if (litColor)
            std::copy(s.lastNormal.begin(), s.lastNormal.end(), p.normal.begin());
        if (draw.method == immediate::ParticleGeometry ||
            (draw.count && !immediate::method(draw.method) && draw.method != ParticleVertex))
            s.lastNormal = mesh.strips[mesh.runs - 1].normal;
        if (environment)
            p.mask |= 256;
        if (cameraFade(draw.method)) {
            p.mask |= 2;
            p.normal = draw.normal;
        }
        if (points) {
            p.normal = draw.normal;
            p.points = *points;
            if (!draw.count)
                std::copy_n(s.lastNormal.begin(), 3, p.points.inheritedNormal.begin());
        }
        fogConstants(draw, p.fog);
        p.alpha = draw.testAlpha ? (draw.alphaFunc << 8) | draw.alphaRef : 7 << 8;
        id<MTLTexture> images[3];
        id<MTLSamplerState> samplers[3];
        for (unsigned i = 0; i < draw.count; ++i) {
            const auto &layer = draw.layers[i];
            p.uv[i] = layer.uv;
            p.bias[i] = layer.sampler.bias;
            images[i] = s.upload(layer.image, ram);
            auto sampler = layer.sampler;
            if (sampler.filter == 1 || layer.image.levels == 1)
                sampler.mip = 0;
            else if (layer.image.colors && sampler.mip == 2)
                sampler.mip = 1;
            samplers[i] = s.sampler(sampler);
            if (!images[i] || !samplers[i])
                return false;
        }
        const bool transient = draw.method == ParticleVertex || immediate::method(draw.method);
        auto *page = transient ? &s.uploads[s.next] : nullptr;
        // Never cache a frame slot on the source mesh. Its contents can
        // change on the next batch, even within this same frame.
        std::shared_ptr<Buffers> gpu = transient ? nullptr : mesh.gpu;
        if (!gpu || gpu->vertices.device != s.device) {
            if (mesh.src.format.skinned)
                gpu = std::make_shared<SkinBuffers>(s.device, mesh);
            else
                gpu = std::make_shared<Buffers>(s.device, mesh, page);
            if (!gpu->vertices || !gpu->indices)
                return false;
            if (!transient)
                mesh.gpu = gpu;
            if (page && gpu->indices == page->buffer)
                ++s.stats.streamed;
            ++s.stats.meshes;
        } else {
            ++s.stats.reused;
        }
        // Signed rigid scenery also draws the sky, before the first
        // depth clear. Wait for world geometry or a character.
        if (s.remains && ram.size() >= 0x1800000 &&
            (!mesh.src.format.signedPosition || mesh.src.format.skinned))
            drawBodies(s, draw, p, ram);
        auto &packet = s.frame.packets.emplace_back();
        packet.mesh = std::move(gpu);
        packet.pipeline = pipeline;
        packet.reference = reference;
        packet.depth = depth;
        packet.cull = draw.cull == 1 ? MTLCullModeBack : draw.cull == 2 ? MTLCullModeFront : MTLCullModeNone;
        packet.program = program;
        packet.blend = draw.blend;
        packet.layers = p.layers;
        for (unsigned i = 0; i < packet.layers; ++i) {
            packet.images[i] = images[i];
            packet.samplers[i] = samplers[i];
        }
        if (s.remains && s.remains->allow && !s.remains->repeat && !transient && !draw.orthographic &&
            mesh.src.format.skinned && draw.motionOwner && ram.size() >= 0x1800000)
            s.remains->collect(ram, mesh, draw, packet, p);
        if (s.motion.limit)
            s.motion.effects.record(s.frame.packets.size() - 1, mesh, draw);
        s.motion.record(s.frame.parameters.size(), mesh, draw, mesh.src.format.skinned ? skin : nullptr, ram,
                        draw.count ? reinterpret_cast<uintptr_t>((__bridge void *)images[0]) : 0, packet.mesh->bounds);
        s.look.record(s.frame.parameters.size(), draw, ram);
        s.frame.parameters.emplace_back().value = p;
        if (fast)
            s.stats.fastQuads += mesh.runs;
        if (program == Program::FlatFog)
            s.stats.flatFogQuads += mesh.runs;
        if (program == Program::FogParticle || program == Program::FlatFog)
            s.motion.fogQuads += mesh.runs;
        if (draw.method == ParticleVertex)
            s.stats.quads += mesh.runs;
        s.stats.actors += mesh.src.format.skinned;
        s.stats.colors += draw.method == immediate::CptColor || draw.method == immediate::MshColor;
        s.stats.arrays += draw.method == immediate::Gouraud || draw.method == immediate::Textured ||
                          draw.method == immediate::ParticleGeometry;
        s.stats.hud += draw.orthographic;
        if (draw.method == immediate::Font)
            s.stats.glyphs += mesh.runs;
        ++s.stats.draws;
        --s.stats.skipped;
        s.stats.triangles += packet.mesh->count / 3;
        return true;
    }
}

Completions drain(Scene &s) {
    @autoreleasepool {
        for (unsigned i = 0; i < std::size(s.pending); ++i)
            s.retire((s.next + i) % std::size(s.pending));
        return s.completions;
    }
}

// Read the actual resolved surface after the queue is idle. No new
// scene submission, guest access or work in the measured stream.
bool copyResolved(Scene &s, std::span<uint32_t> pixels, unsigned view) {
    @autoreleasepool {
        const auto [w, h, samples, trueColor] = s.size;
        if (s.kind != Output::Private || pixels.size() != size_t(w) * h ||
            !s.completions.completed || s.completions.failed)
            return false;
        for (auto command : s.pending)
            if (command)
                return false;
        const auto last = s.latestSlot();
        if (view > s.counts[last])
            return false;
        auto staging = s.target(MTLPixelFormatRGBA8Unorm, 1, MTLStorageModeShared);
        auto command = [s.queue commandBuffer];
        auto blit = [command blitCommandEncoder];
        if (!staging || !blit)
            return false;
        auto image = view ? s.views[last][view - 1] : (s.published ?: s.output);
        [blit copyFromTexture:image toTexture:staging];
        [blit endEncoding];
        [command commit];
        [command waitUntilCompleted];
        if (command.status != MTLCommandBufferStatusCompleted)
            return false;
        [staging getBytes:pixels.data() bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h)
              mipmapLevel:0];
        return true;
    }
}

// Copy only changed transient packets. Reserve all their independent views
// together. If the frame page fills, keep the original vertices in every view.
static void uploadEffects(Scene &s, unsigned &views) {
    auto &page = s.uploads[s.next];
    const auto &effects = s.motion.effects;
    unsigned copies = 0;
    if (views && page.used) {
        auto *base = static_cast<uint8_t *>(page.buffer.contents);
        for (const auto &batch : effects.current.batches) {
            if (!batch.moving)
                continue;
            auto &packet = s.frame.packets[batch.packet];
            const auto &mesh = *packet.mesh;
            // Dense smoke shares one read-only shading pass for the two
            // closest views. Earlier independent views still get motion.
            const unsigned count = views - (s.shared[s.next] && sharedParticle(packet.program));
            const unsigned size = batch.count * EffectHistory::BytesPerQuad;
            if (!count || mesh.vertices != page.buffer || size * count > page.Capacity - page.used)
                continue;
            for (unsigned i = 0; i < count; ++i) {
                packet.earlier[i] = page.used;
                std::memcpy(base + page.used, base + mesh.vertexOffset, size);
                effects.blend(batch, base + page.used, motion::phase(i, views));
                page.used += size;
                ++copies;
            }
            ++s.stats.moving;
        }
    }
    // A shared pass or a spill may leave only unchanged poses.
    if (!s.stats.moving && s.motion.moves.empty()) {
        views = 0;
        s.shared[s.next] = false;
    }
    static const bool report = std::getenv("RISING_SUN_MOTION_REPORT");
    if (report && s.motion.limit) {
        const auto &objects = s.motion.objects;
        std::fprintf(stderr, "[eagl-motion] tick=%u views=%u actors=%u rigid=%u held=%u "
                     "particles=%u/%zu tracers=%u/%u copies=%u paired=%u\n",
                     s.motion.tick, views, objects.actors, objects.rigid, objects.held,
                     effects.particles, effects.current.samples.size() - effects.seenTracers,
                     effects.tracers, effects.seenTracers, copies, unsigned(s.shared[s.next]));
    }
}

// The VI owns full-size textures. Reuse one temporary per queue, resolving
// and expanding each pose before encoding the next. No CPU readback.
static bool fitScene(Scene &s) {
    auto &target = s.fitted;
    auto *session = play::session;
    const bool native60 = s.nativeRaster.tick != 0;
    if (!target.expand || !session || !s.depthClear || s.verifyViews ||
        (!native60 && (s.stats.historyCopies || s.stats.historyBlends ||
                       !s.motion.panel60 || session->presentation != motion::Native)))
        return false;
    const auto size = native60 ? s.nativeRaster.fit(s.size) :
        s.motion.sampling.fit(s.size, motion::picture, s.motion.tick, session->motionEpoch);
    if (size == s.size)
        return false;
    if (target.resolve.width != size.width || target.resolve.height != size.height) {
        auto depth = s.target(MTLPixelFormatDepth32Float, size.samples, MTLStorageModeMemoryless, false, size);
        auto color = size.samples == 1 ? nil :
            s.target(MTLPixelFormatRGBA8Unorm, size.samples, MTLStorageModeMemoryless, false, size);
        auto resolve = s.target(MTLPixelFormatRGBA8Unorm, 1, MTLStorageModePrivate, false, size);
        if (!resolve || !depth || (size.samples > 1 && !color))
            return false;
        target = {target.expand, color, depth, resolve};
    }
    s.fittedWidth[s.next] = size.width;
    return true;
}

// One linear upload per scene. Never write constants in use by an
// outstanding GPU command buffer, even when a later draw shares its mesh.
static bool upload(Scene &s) {
    const auto &data = s.frame.parameters;
    const auto bytes = data.size() * sizeof(Parameters);
    auto &count = s.counts[s.next];
    // The four-sample pass adds a resolve and extra bandwidth. Use it
    // for a full mesh of fast quads or costly fogged particle batches.
    // Differently turned views cannot share a single billboard position.
    // Skip preview for framebuffer feedback, including its seed frame.
    const bool turning = s.look.sample(s.motion.history, s.motion.tick,
        !s.stats.historyCopies && !s.stats.skipped && !s.stats.immediateMisses);
    s.fittedWidth[s.next] = 0;
    const bool fitted = fitScene(s);
    s.step[s.next] = fitted ? s.motion.sampling.step : Supersampling::Selected;
    const auto width = fitted ? s.fittedWidth[s.next] : s.size.width;
    s.rasterSamples[s.next] = {s.nativeRaster.tick ? s.nativeRaster.generation : 0, width};
    const bool dense = !fitted && !turning && s.motion.limit && !s.stats.historyCopies &&
                       (s.stats.fastQuads >= MaxVertices / 4 || (!s.verifyViews && s.motion.shareFog())) &&
                       preparePair(s);
    s.shared[s.next] = false;
    const bool share = dense && !s.motion.pairCooldown;
    count = s.motion.finish(!s.stats.skipped && !s.stats.immediateMisses, s.verifyViews, dense, fitted);
    if (play::session && play::session->profiling && (s.motion.limit || s.nativeRaster.tick))
        std::fprintf(stderr, "[eagl-raster] update=%u width=%u height=%u samples=%u short_queue=%u early_trim=%u\n",
                     s.motion.tick, width,
                     fitted ? unsigned(s.fitted.resolve.height) : s.size.height, s.size.samples,
                     unsigned(s.motion.shortQueue && s.motion.panel60 && !s.verifyViews &&
                              play::session->presentation == motion::Native),
                     unsigned(s.motion.drift.earlyTrim == s.motion.tick));
    for (unsigned i = 0; i < count; ++i) {
        auto &view = s.views[s.next][i];
        if (!view)
            view = s.target(MTLPixelFormatRGBA8Unorm, 1, MTLStorageModePrivate);
        if (!view)
            count = 0;
    }
    if (!bytes)
        return true;
    auto &buffer = s.constants[s.next];
    if (buffer.length < bytes * (1 + count)) {
        constexpr size_t page = 64 * 1024;
        const auto total = bytes * (1 + count);
        auto larger = [s.device newBufferWithLength:((total + page - 1) / page) * page
                                           options:MTLResourceStorageModeShared];
        if (larger)
            buffer = larger;
        else {
            count = 0;
            if (buffer.length < bytes)
                buffer = [s.device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
            if (!buffer)
                return false;
        }
    }
    s.shared[s.next] = share && count > 0;
    uploadEffects(s, count);
    auto *base = static_cast<Parameters *>(buffer.contents);
    std::memcpy(base, data.data(), bytes);
    if (fitted) {
        for (size_t j = 0; j < data.size(); ++j) {
            auto &p = base[j].value;
            p.projection[6] *= float(s.size.width) / s.fitted.resolve.width;
            p.projection[7] *= float(s.size.height) / s.fitted.resolve.height;
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        const float fraction = motion::phase(i, count);
        auto *poses = base + (i + 1) * data.size();
        std::memcpy(poses, base, bytes);
        for (auto &move : s.motion.moves) {
            auto &p = poses[move.draw].value;
            auto &target = move.slot == ViewHistory::Model ? p.model :
                           move.slot == ViewHistory::Texture ? p.uv[0] : p.actor.rows[move.slot];
            target = ViewHistory::at(move.previous, target, fraction);
        }
        s.look.rotate(poses, fraction);
        if (i + 1 == count && s.shared[s.next]) {
            for (size_t j = 0; j < data.size(); ++j) {
                base[j].value.mask |= 3u << 16;
                poses[j].value.mask |= 12u << 16;
            }
        }
    }
    s.look.rotate(base, 1.f);
    return true;
}

static bool beginPair(Scene &s) {
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    auto color = pass.colorAttachments[0];
    color.texture = s.pair.color;
    color.clearColor = MTLClearColorMake(0, 0, 0, 0);
    color.loadAction = MTLLoadActionClear;
    color.storeAction = MTLStoreActionStore;
    pass.depthAttachment.texture = s.pair.depth;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 0;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    [pass setSamplePositions:s.pair.positions count:4];
    s.encoder = [s.command renderCommandEncoderWithDescriptor:pass];
    return s.encoder != nil;
}

static bool resolvePair(Scene &s) {
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = s.output;
    pass.colorAttachments[1].texture = s.views[s.next][s.counts[s.next] - 1];
    auto enc = [s.command renderCommandEncoderWithDescriptor:pass];
    if (!enc)
        return false;
    [enc setRenderPipelineState:s.pair.resolve];
    [enc setFragmentTexture:s.pair.color atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    return true;
}

// Replay consumes only Metal resources. Both paths bind the same constants
// and preserve draw order across all depth clears and the final MSAA resolve.
static bool renderView(Scene &s, bool general, id<MTLTexture> output, NSUInteger offset) {
    const bool inPass = !general && s.depthClear;
    unsigned splits = inPass ? 0 : s.stats.clears;
    const bool paired = s.shared[s.next] && offset == 0;
    const size_t bytes = s.frame.parameters.size() * sizeof(Parameters);
    const unsigned view = offset ? offset / bytes : 0;
    const size_t pairedOffset = s.counts[s.next] * bytes;
    if (!(paired ? beginPair(s) : passWithFreshDepth(s, MTLLoadActionClear, output, !splits)))
        return false;
    const auto buffer = s.constants[s.next];
    // Packets retain immutable resources through submission. Compare
    // identity only inside this encoder, never across views or clears.
    const Packet *last = nullptr;
    for (const auto &packet : s.frame.packets) {
        const auto enc = s.encoder;
        if (!packet.pipeline) {
            last = nullptr;
            if (inPass) {
                [enc setRenderPipelineState:paired ? s.pair.clear : s.depthClear];
                [enc setDepthStencilState:s.depthState(7, true)];
                [enc setCullMode:MTLCullModeNone];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                continue;
            }
            // Reference comparison and fallback when the depth pipeline
            // is unavailable. Only backed attachments can take this path.
            [enc endEncoding];
            --splits;
            if (!passWithFreshDepth(s, MTLLoadActionLoad, output, !splits))
                return false;
            continue;
        }
        const auto &gpu = *packet.mesh;
        if (!last || last->pipeline != packet.pipeline) {
            auto pipeline = paired ? s.pair.pipelines[static_cast<unsigned>(packet.program)][packet.blend] :
                            general ? packet.reference : packet.pipeline;
            [enc setRenderPipelineState:pipeline];
        }
        if (!last || last->depth != packet.depth)
            [enc setDepthStencilState:packet.depth];
        if (!last || last->cull != packet.cull)
            [enc setCullMode:packet.cull];
        if (!last || last->mesh != packet.mesh)
            [enc setVertexBuffer:gpu.vertices
                          offset:view && packet.earlier[view - 1] ? packet.earlier[view - 1] : gpu.vertexOffset
                         atIndex:0];
        if (!last) {
            [enc setVertexBuffer:buffer offset:offset atIndex:1];
            [enc setFragmentBuffer:buffer offset:offset atIndex:0];
        } else {
            [enc setVertexBufferOffset:offset atIndex:1];
            [enc setFragmentBufferOffset:offset atIndex:0];
        }
        for (unsigned i = 0; packet.layers && i < 3; ++i) {
            const unsigned j = i < packet.layers ? i : 0;
            const unsigned prior = last && i < last->layers ? i : 0;
            if (!last || !last->layers || last->images[prior] != packet.images[j])
                [enc setFragmentTexture:packet.images[j] atIndex:i];
            if (!last || !last->layers || last->samplers[prior] != packet.samplers[j])
                [enc setFragmentSamplerState:packet.samplers[j] atIndex:i];
        }
        // The comparison path rebinds every resource independently.
        if (!general)
            last = &packet;
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:gpu.count
                         indexType:MTLIndexTypeUInt16 indexBuffer:gpu.indices indexBufferOffset:gpu.indexOffset];
        if (paired && !sharedParticle(packet.program)) {
            if (const auto earlier = packet.earlier[s.counts[s.next] - 1])
                [enc setVertexBufferOffset:earlier atIndex:0];
            [enc setVertexBufferOffset:offset + pairedOffset atIndex:1];
            [enc setFragmentBufferOffset:offset + pairedOffset atIndex:0];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:gpu.count
                             indexType:MTLIndexTypeUInt16 indexBuffer:gpu.indices indexBufferOffset:gpu.indexOffset];
        }
        offset += sizeof(Parameters);
    }
    if (s.stats.historyBlends) {
        [s.encoder setRenderPipelineState:s.blendHistory];
        [s.encoder setDepthStencilState:s.depthState(7, false)];
        [s.encoder setCullMode:MTLCullModeNone];
        [s.encoder setFragmentTexture:s.history atIndex:0];
        // Fragment positions are in raster pixels. History stays at its original
        // size and is updated from the expanded output once per real frame.
        const auto width = s.fittedWidth[s.next];
        const unsigned params[] = {width ? width : s.size.width,
                                   width ? unsigned(s.fitted.resolve.height) : s.size.height,
                                   s.blur.alpha, unsigned(s.blur.half)};
        [s.encoder setFragmentBytes:params length:sizeof(params) atIndex:0];
        [s.encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    [s.encoder endEncoding];
    s.encoder = nil;
    if (s.fittedWidth[s.next]) {
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = output;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto encoder = [s.command renderCommandEncoderWithDescriptor:pass];
        if (!encoder)
            return false;
        [encoder setRenderPipelineState:s.fitted.expand];
        [encoder setFragmentTexture:s.fitted.resolve atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
    return !paired || resolvePair(s);
}

static id<MTLCommandBuffer> submit(Scene &s, bool general) {
    s.command = [s.queue commandBuffer];
    const auto bytes = s.frame.parameters.size() * sizeof(Parameters);
    // All poses sample the same previous game frame during a blur.
    // Only the real resolve below advances the feedback texture.
    // Submit in temporal order and pair the two closest poses at the end.
    // Earlier poses keep their independent constants and sample pattern.
    const unsigned separate = s.counts[s.next] - unsigned(s.shared[s.next]);
    for (unsigned i = 0; i < separate; ++i)
        if (!renderView(s, general, s.views[s.next][i], (i + 1) * bytes))
            return nil;
    if (!renderView(s, general, s.output, 0))
        return nil;
    auto command = s.command;
    s.command = nil;
    s.previous = {};
    if (s.stats.historyCopies) {
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        auto c = pass.colorAttachments[0];
        c.texture = s.history;
        c.loadAction = MTLLoadActionDontCare;
        c.storeAction = MTLStoreActionStore;
        auto copy = [command renderCommandEncoderWithDescriptor:pass];
        if (!copy)
            return nil;
        [copy setRenderPipelineState:s.copyHistory];
        [copy setFragmentTexture:s.output atIndex:0];
        [copy drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [copy endEncoding];
        s.previous = s.blur;
    }
    [command commit];
    return command;
}

static bool readPixels(Scene &s, id<MTLCommandBuffer> command, std::span<uint32_t> pixels, unsigned &us) {
    [command waitUntilCompleted];
    if (command.status != MTLCommandBufferStatusCompleted)
        return false;
    const double start = command.GPUStartTime, end = command.GPUEndTime;
    if (start > 0 && end > start && end - start < 1000)
        us = static_cast<unsigned>(std::round((end - start) * 1e6));
    const auto [w, h, samples, trueColor] = s.size;
    [s.output getBytes:pixels.data() bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h)
           mipmapLevel:0];
    return true;
}

bool finish(Scene &s, SceneStats &stats, std::span<uint32_t> pixels, bool preservePrevious) {
    @autoreleasepool {
        if (!std::exchange(s.recording, false))
            return false;
        stats = s.stats;
        if ((!pixels.empty() && (s.kind == Output::Private || pixels.size() != s.size.width * s.size.height)) ||
            (s.kind == Output::CompareRGB && pixels.empty()) || !upload(s))
            return false;
        // Optional offscreen profiling only. Isolate this submission
        // from earlier queue work without advancing the game a second
        // time, reading pixels or updating blur history twice.
        const bool profile = s.verifyViews && std::getenv("RISING_SUN_OFFSCREEN") &&
                             std::getenv("RISING_SUN_EAGL_PROFILE_PAIRS");
        if (profile) {
            auto fence = [s.queue commandBuffer];
            [fence commit];
            [fence waitUntilCompleted];
            if (fence.status != MTLCommandBufferStatusCompleted)
                return false;
        }
        if (preservePrevious && !preserveOutput(s))
            return false;
        auto command = submit(s, false);
        if (!command)
            return false;
        if (profile) {
            [command waitUntilCompleted];
            const double us = (command.GPUEndTime - command.GPUStartTime) * 1e6;
            if (command.status != MTLCommandBufferStatusCompleted ||
                !(command.GPUStartTime > 0 && us >= .5 && us < 1e9))
                return false;
            std::fprintf(stderr, "[eagl-profile] tick=%u views=%u gpu_us=%u\n",
                         s.motion.tick, s.counts[s.next], unsigned(std::round(us)));
        }
        if (pixels.empty()) {
            if (s.kind == Output::Private && play::session)
                play::session->fittedWidth = s.fittedWidth[s.next];
            stats.views = s.counts[s.next];
            stats.paired = s.shared[s.next];
            stats.moving = stats.views ? s.motion.moves.size() + s.stats.moving : 0;
            s.published = nil;
            s.pending[s.next] = command;
            s.next = (s.next + 1) % std::size(s.pending);
            return true;
        }
        if (!readPixels(s, command, pixels, stats.optimizedUs))
            return false;
        if (s.kind == Output::CompareRGB) {
            std::vector<uint32_t> other(pixels.size());
            if (!readPixels(s, submit(s, true), other, stats.generalUs))
                return false;
            stats.replayDraws = stats.draws;
            for (size_t i = 0; i < other.size(); ++i)
                stats.changedRGB += ((pixels[i] ^ other[i]) & 0xffffffu) != 0;
        }
        return true;
    }
}
} // namespace enhanced::eagl
