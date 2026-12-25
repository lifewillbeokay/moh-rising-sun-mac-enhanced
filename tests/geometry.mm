// SPDX-License-Identifier: GPL-3.0-or-later
#include "GeometryMetal.hpp"
#include <cassert>
#include <string_view>

using namespace enhanced;
using namespace enhanced::geometry;
namespace {
// Model the Metal stream allocator with a deliberately nonzero start to
// detect byte/element confusion and missed alignment on mixed bindings.
struct Tracker {
    enum class UploadBuffer { Vertex, Index };
    enum class AlignMask { None };
    struct Map {
        id<MTLBuffer> gpu_buffer;
        size_t gpu_offset;
    };
    MRCOwned<id<MTLBuffer>> ring;
    id<MTLBuffer> vertices = nil, indices = nil;
    size_t pos = 4;
    unsigned uploads = 0;

    explicit Tracker(id<MTLDevice> device)
        : ring(MRCTransfer([device newBufferWithLength:16384 options:MTLResourceStorageModeShared])) {}
    std::pair<void *, size_t> Preallocate(UploadBuffer, size_t count) {
        assert(pos + count <= [ring length]);
        return {static_cast<uint8_t *>([ring contents]) + pos, pos};
    }
    Map CommitPreallocation(UploadBuffer, size_t count, AlignMask) {
        ++uploads;
        auto start = pos;
        pos += count;
        return {ring, start};
    }
    void SetVerticesAndIndices(id<MTLBuffer> v, id<MTLBuffer> i) {
        vertices = v;
        indices = i;
    }
};

void gates(bool disabled) {
    assert(!stage(36));
    Session s;
    play::session = &s;
    assert(!stage(36));
    s.single = true;
    assert(!stage(36));
    s.logical = 1;
    assert(stage(36) == !disabled);
    assert(stage(40) == !disabled);
    assert(!stage(0) && !stage(11) && !stage(15) && !stage(192));
    s.pausedView = true;
    assert(!stage(40));
    play::session = nullptr;
}

using Triangle = std::array<float, 9>;
constexpr Triangle full{-1, -1, 0, 3, -1, 0, -1, 3, 0};
constexpr std::array<uint16_t, 3> order{0, 1, 2}, reverse{1, 0, 2};
constexpr unsigned stride = 12;
Bytes bytes(const Triangle &v) {
    return {reinterpret_cast<const uint8_t *>(v.data()), sizeof(v)};
}

struct Fixture {
    Tracker tracker;
    Session s;
    id<MTLDevice> device;
    explicit Fixture(id<MTLDevice> d) : tracker(d), device(d) {
        cache.reset();
        s.single = true;
    }
    Mesh submit(unsigned tick, const Triangle &triangle, std::span<const uint16_t> idx,
                bool strip = false) {
        s.logical = tick;
        auto result = cache.submit(tracker, device, s, bytes(triangle), stride, idx, strip);
        assert(tracker.vertices == result.vertices.buffer && tracker.indices == result.indices.buffer);
        assert(!memcmp(static_cast<uint8_t *>([tracker.vertices contents]) +
                           result.vertices.base * stride,
                       triangle.data(), sizeof(triangle)));
        assert(!memcmp(static_cast<uint16_t *>([tracker.indices contents]) + result.indices.base,
                       idx.data(), idx.size_bytes()));
        return result;
    }
};

void streams(id<MTLDevice> device) {
    Fixture f(device);
    const auto a = f.submit(1, full, order);
    assert(a.vertices.base == 1 && a.indices.base == 24);
    f.submit(1, full, order);
    assert(f.tracker.uploads == 4 && cache.vertices.counts.inserts == 0);
    const auto b = f.submit(2, full, order);
    const auto c = f.submit(3, full, order);
    assert(b.vertices.buffer != a.vertices.buffer && b.indices.buffer != a.indices.buffer);
    assert(b.vertices.buffer == c.vertices.buffer && b.indices.buffer == c.indices.buffer);
    assert(b.vertices.uploaded == sizeof(full) && b.indices.uploaded == sizeof(order));
    assert(!c.vertices.uploaded && !c.indices.uploaded && f.tracker.uploads == 4);
    assert(cache.vertices.counts.saved == sizeof(full) && cache.indices.counts.saved == sizeof(order));

    auto changed = full;
    changed[6] = 2; // collision in an unsampled position
    assert(fingerprint(bytes(changed), stride) == fingerprint(bytes(full), stride));
    const auto v = f.submit(4, changed, order);
    assert(v.vertices.buffer == f.tracker.ring.Get() && v.indices.buffer == b.indices.buffer);
    assert(v.vertices.uploaded && !v.indices.uploaded);
    const auto i = f.submit(5, full, reverse);
    assert(i.vertices.buffer == b.vertices.buffer && i.indices.buffer == f.tracker.ring.Get());
    assert(!i.vertices.uploaded && i.indices.uploaded);
    const auto invalid = f.submit(6, full, std::array<uint16_t, 3>{2, 3, 1});
    assert(invalid.vertices.uploaded && invalid.indices.uploaded);
    const std::array<uint16_t, 4> restart{0, 1, 2, 0xffff};
    f.submit(6, full, restart, true);
    f.submit(7, full, restart, true);
    assert(!f.submit(8, full, restart, true).indices.uploaded);
    assert(f.submit(8, full, restart, false).indices.uploaded);
    ++f.s.motionEpoch;
    assert(f.submit(9, full, order).vertices.buffer == f.tracker.ring.Get());
    assert(cache.vertices.counts.hits == 0 && cache.indices.counts.hits == 0);
    f.submit(10, full, order);
    assert(!f.submit(11, full, order).vertices.uploaded);
    assert(f.submit(1, full, order).vertices.uploaded); // rewind
    f.device = nil;
    f.submit(2, full, order);
    assert(f.submit(3, full, order).vertices.uploaded);
}

void eviction(id<MTLDevice> device) {
    Pool<1, 40, 4> cache;
    auto v = full;
    assert(!cache.lookup(device, {}, 12, 1).buffer);
    assert(!cache.lookup(device, bytes(v), 0, 1).buffer);
    assert(!cache.lookup(device, bytes(v), 13, 1).buffer);
    assert(!cache.lookup(device, std::array<uint8_t, 48>{}, 12, 1).buffer);
    assert(!cache.lookup(device, bytes(v), 12, 1).buffer);
    auto old = MRCRetain(cache.lookup(device, bytes(v), 12, 2).buffer);
    assert(old);
    v[0] = 9;
    assert(!cache.lookup(device, bytes(v), 12, 3).buffer);
    auto now = cache.lookup(device, bytes(v), 12, 4);
    assert(now.buffer && old.Get() != now.buffer);
    assert(!memcmp([old contents], full.data(), sizeof(full)));
    assert(cache.counts.evicted == 1 && !cache.lookup(device, bytes(full), 12, 5).buffer);
}

void render(id<MTLDevice> device) {
    Fixture f(device);
    auto offscreen = full;
    offscreen[0] = 10;
    for (unsigned tick : {1, 2}) {
        f.submit(tick, offscreen, reverse);
        f.submit(tick, full, order);
    }
    const auto m = f.submit(3, full, order);
    assert(m.vertices.base && m.indices.base && !m.vertices.uploaded && !m.indices.uploaded);
    auto lib = MRCTransfer([device newLibraryWithSource:
        @"#include <metal_stdlib>\nusing namespace metal;\n"
        "vertex float4 v(device const packed_float3 *p [[buffer(0)]], uint n [[vertex_id]])"
        "{return float4(p[n],1);}"
        "fragment float4 f() { return float4(1,0,0,1); }" options:nil error:nullptr]);
    assert(lib);
    auto desc = MRCTransfer([MTLRenderPipelineDescriptor new]);
    auto vs = MRCTransfer([lib newFunctionWithName:@"v"]);
    auto fs = MRCTransfer([lib newFunctionWithName:@"f"]);
    desc.Get().vertexFunction = vs;
    desc.Get().fragmentFunction = fs;
    desc.Get().colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    auto pipe = MRCTransfer([device newRenderPipelineStateWithDescriptor:desc error:nullptr]);
    assert(pipe);
    auto queue = MRCTransfer([device newCommandQueue]);
    auto cmd = [queue commandBuffer];
    auto td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                               width:32 height:32 mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget;
    td.storageMode = MTLStorageModeShared;
    auto target = MRCTransfer([device newTextureWithDescriptor:td]);
    for (unsigned pass : {0, 1}) {
        auto rp = [MTLRenderPassDescriptor renderPassDescriptor];
        auto a = rp.colorAttachments[0];
        a.texture = target;
        a.loadAction = MTLLoadActionClear;
        a.storeAction = MTLStoreActionStore;
        auto enc = [cmd renderCommandEncoderWithDescriptor:rp];
        [enc setRenderPipelineState:pipe];
        [enc setVertexBuffer:m.vertices.buffer offset:0 atIndex:0];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:3 indexType:MTLIndexTypeUInt16
                       indexBuffer:m.indices.buffer indexBufferOffset:m.indices.base * sizeof(uint16_t)
                     instanceCount:1 baseVertex:m.vertices.base baseInstance:0];
        [enc endEncoding];
        if (!pass)
            cache.reset(); // the same command buffer must retain the draw through replay
    }
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted);
    std::array<uint32_t, 32 * 32> pixels;
    [target getBytes:pixels.data() bytesPerRow:128 fromRegion:MTLRegionMake2D(0, 0, 32, 32)
         mipmapLevel:0];
    for (auto pixel : pixels)
        assert(pixel == 0xff0000ff);
}
} // namespace

int main(int argc, char **argv) {
    @autoreleasepool {
        assert(argc == 2);
        std::string_view mode(argv[1]);
        gates(mode == "off");
        if (mode == "off")
            return 0;
        auto device = MRCTransfer(MTLCreateSystemDefaultDevice());
        if (!device)
            return 77;
        if (mode == "streams") streams(device);
        else if (mode == "eviction") eviction(device);
        else if (mode == "render") render(device);
        else return 1;
        cache.reset();
    }
}
