// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EaglDraw.hpp"
#include "EaglSkin.hpp"
#include "Motion.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <new>
#include <span>
#include <string_view>
#include <utility>

struct TCacheEntry;
struct TextureConfig;

namespace enhanced::eagl {
// RenderContext::BeginFrame / EndFrame and the depth-clear branch
// inside ViewPort::ClearViewPort. The JIT can inline the function entry.
constexpr unsigned BeginFrame = 0x801dc5fc, EndFrame = 0x801db8a0, ClearView = 0x801e3428;
constexpr bool boundary(unsigned pc) {
    return pc == BeginFrame || pc == EndFrame || pc == ClearView;
}
enum class Mode { Off, Verify, Native, Direct };
inline Mode mode() {
    static const auto selected = [] {
        const char *v = std::getenv("RISING_SUN_EAGL");
        if (std::getenv("RISING_SUN_NO_NATIVE_RENDERER") ||
            std::getenv("RISING_SUN_NO_NATIVE_GEOMETRY"))
            return Mode::Off;
        // Enhanced installs its launch settings before the JIT compiles hooks.
        // An explicit probe or reference override always takes priority.
        if (!v)
            return play::session && play::session->directRenderer ? Mode::Direct : Mode::Off;
        const std::string_view name(v);
        if (name == "direct")
            return Mode::Direct;
        return name == "verify" ? Mode::Verify : name == "native" ? Mode::Native : Mode::Off;
    }();
    return selected;
}

// The visible timing probe uses the playable mesh bridge outside the
// direct interval. Full vertex comparisons remain in Verify mode only.
inline bool displayTest() {
    static const bool enabled = [] {
        const auto *v = std::getenv("RISING_SUN_EAGL_STREAM");
        return mode() == Mode::Native && v && std::string_view(v) == "present" &&
               std::getenv("RISING_SUN_CAPTURE_UPDATE") && !std::getenv("RISING_SUN_OFFSCREEN");
    }();
    return enabled;
}
inline bool directPlay() { return mode() == Mode::Direct; }
inline bool sceneReplay() {
    return directPlay() || mode() == Mode::Verify || displayTest();
}
inline bool captureScene() {
    return directPlay() || (sceneReplay() && std::getenv("RISING_SUN_CAPTURE_UPDATE"));
}

using Bytes = std::span<const uint8_t>;
using Streams = std::array<uint32_t, 6>;
constexpr Streams strides{6, 3, 4, 4, 4, 4};
constexpr unsigned MaxVertices = 4096, MaxList = 48 * 1024, MaxSpan = 128 * 1024;
constexpr uint32_t Base = 0x80000000;

// GR8E69 v0 RenderMoh3_* returns from ProcessPCode. Each passes sp+8
// as PCodeData. Limit capture to methods with verified parameter order.
struct Format {
    unsigned fields = 0;
    bool signedPosition = false, skinned = false;
    // Color-only meshes keep the common output layout, with a zero
    // normal. The source has no normal index and no texture coordinates.
    bool colorOnly() const { return fields == 3; }
    unsigned stride() const { return 28 + (fields - 3) * 8; }
    bool operator==(const Format &) const = default;
};
constexpr Format method(uint32_t pc) {
    switch (pc) {
    case 0x801d6c5c: // Skin_LitTextureObjectFog
    case 0x801d75d0: return {4, true, true}; // PlayerSkin
    case 0x801c5704: // Cpt_Falloff_Texture1Envmap uses a single UV and no fade stage
    case WorldEnvironment:
    case 0x801b7e68: // Cpt_Texture1
    case 0x801c22cc: // Cpt_Falloff_Texture1
        return {4, false};
    case 0x801b98a8: // Cpt_Texture1Lightmap
    case WorldTwoUV:
    case 0x801bceac: // Cpt_Texture2
    case 0x801c3fe4: // Cpt_Falloff_Texture2
        return {5, false};
    case 0x801bef64: return {6, false}; // Cpt_Texture2Lightmap
    // Both Msh Envmap variants on GR8E69 bind just TEX0, even the
    // one named Texture2Envmap. World (Cpt) variants use other layouts.
    case RigidFade1:
    case RigidEnvironment:
    case 0x801cfab4: // Msh_Texture1Envmap
    case 0x801d1340: // Msh_Texture2Envmap
    case 0x801c8554: return {4, true};  // Msh_Texture1
    case 0x801ce110: return {6, true};  // Msh_Texture2Lightmap
    case RigidFade2:
    case 0x801ca190: // Msh_Texture1Lightmap
    case 0x801cbe5c: return {5, true};  // Msh_Texture2
    default: return {};
    }
}

struct Source {
    Format format;
    Streams bases{};
    uint32_t address = 0, size = 0;
    unsigned wide = 0; // one bit per 16-bit attribute index
    unsigned indexBytes() const { return format.fields - format.colorOnly() + std::popcount(wide); }
    bool operator==(const Source &) const = default;
};

// CPU frame location of the interpreter output in the supported methods.
constexpr unsigned PCodeStackOffset = 8;

inline Source read(play::Memory m, uint32_t sp, Format format) {
    using guest::PCode;
    if (!m.ram || !m.contains(sp, PCodeStackOffset + sizeof(PCode)) ||
        format.fields < 3 || format.fields > 6 || (format.skinned && format.fields != 4))
        return {};
    const auto p = sp + PCodeStackOffset;
    const auto params = m.word(p + offsetof(PCode, parameters));
    const auto block = m.word(p + offsetof(PCode, block));
    Source src{format, {}, m.word(p + offsetof(PCode, displayList)),
               m.word(p + offsetof(PCode, displayBytes))};
    // Target bool fields occupy whole words. drawArrays has no authored list.
    if ((format.skinned ? block != 0 : (block != 3 && block != 4)) ||
        m.word(p + offsetof(PCode, drawArrays)) ||
        !m.contains(params, (format.skinned ? 11 : 4 + format.fields) * sizeof(guest::Parameter)) ||
        !src.size || src.size > MaxList || (src.size & 31) || (src.address & 31) ||
        !m.contains(src.address, src.size))
        return {};
    constexpr Streams slots{4, 6, 5, 7, 8, 9};
    constexpr Streams index8{offsetof(PCode, narrowPosition), offsetof(PCode, narrowNormal),
                             offsetof(PCode, narrowColor), offsetof(PCode, narrowUV[0]),
                             offsetof(PCode, narrowUV[1]), offsetof(PCode, narrowUV[2])};
    for (unsigned i = 0; i < format.fields; ++i) {
        if (format.colorOnly() && i == 1) {
            src.bases[i] = src.bases[0];
            continue;
        }
        // Actors have a direct matrix byte instead of an indexed color.
        if (format.skinned && i == 2) {
            src.bases[i] = src.bases[0];
            continue;
        }
        constexpr Streams skinSlots{6, 7, 0, 8};
        const auto a = m.word(params + guest::parameterValueOffset(format.skinned ? skinSlots[i] : slots[i]));
        const auto narrow = m.word(p + index8[i]);
        if (narrow > 1 || !m.contains(a, strides[i]))
            return {};
        src.wide |= (1u - narrow) << i;
        src.bases[i] = a - Base;
    }
    src.address -= Base;
    return src;
}

struct Strip {
    unsigned count = 0;
    // Preserve all four lanes that the ARM64 loader exposes to Z freeze
    // and later draws using the last normal, including across a batch flush.
    std::array<std::array<float, 4>, 3> positions;
    std::array<float, 4> normal;
};

inline unsigned u16be(const uint8_t *p) { return p[0] * 256u + p[1]; }
inline Streams indicesOf(const uint8_t *p, const Source &src) {
    Streams result{};
    if (src.format.skinned)
        result[2] = *p++;
    for (unsigned i = 0; i < src.format.fields; ++i) {
        if ((src.format.skinned && i == 2) || (src.format.colorOnly() && i == 1))
            continue;
        if (src.wide & (1u << i)) {
            result[i] = u16be(p);
            p += 2;
        } else {
            result[i] = *p++;
        }
    }
    return result;
}
inline void convert(const Streams &indices, const Source &src, const uint8_t *ram,
                    uint8_t *out, Strip &strip, unsigned remaining) {
    auto input = [&](unsigned i) { return ram + src.bases[i] + indices[i] * strides[i]; };
    std::array<float, 4> p, n;
    for (unsigned i = 0; i < 4; ++i) {
        const int v = u16be(input(0) + 2 * i);
        p[i] = (src.format.signedPosition ? int16_t(v) : v) / (src.format.skinned ? 1024.f : 256.f);
        n[i] = src.format.colorOnly() ? 0.f : int8_t(input(1)[i]) / 64.f;
    }
    if (remaining < 3)
        strip.positions[remaining] = p;
    if (!remaining)
        strip.normal = n;
    std::memcpy(out, p.data(), 12);
    std::memcpy(out + 12, n.data(), 12);
    if (src.format.skinned) {
        const uint32_t slot = indices[2] / 3;
        std::memcpy(out + 24, &slot, 4);
    } else {
        std::memcpy(out + 24, input(2), 4);
    }
    for (unsigned i = 3; i < src.format.fields; ++i) {
        const float uv[]{int16_t(u16be(input(i))) / 1024.f, int16_t(u16be(input(i) + 2)) / 1024.f};
        std::memcpy(out + 28 + 8 * (i - 3), uv, 8);
    }
}

constexpr unsigned ParticleVertex = 0x80060e3c; // Both emitter branches, before the first GX store
struct ParticleBatch;
struct Buffers;
struct Mesh {
    std::shared_ptr<Buffers> gpu;
    Source src{};
    unsigned first = 0, span = 0, vertices = 0, runs = 0, padding = 0;
    unsigned probePixels = 0, slots = 0;
    uint64_t firstDraw = 0, lastDraw = 0;
    std::unique_ptr<uint8_t[]> storage;
    std::unique_ptr<Strip[]> strips;
    std::span<const uint32_t> seeds; // Only valid during ParticleBatch::flush.
    unsigned allocation() const {
        return storage ? src.size + span + vertices * src.format.stride() + runs * sizeof(Strip) : 0;
    }
    unsigned cycles() const { return 12 * vertices + 6 * (runs + padding); }
    const uint8_t *data() const { return storage.get() + src.size + span; }
    bool matches(Bytes ram) const {
        return storage && uint64_t(src.address) + src.size <= ram.size() &&
               uint64_t(first) + span <= ram.size() &&
               !std::memcmp(storage.get(), ram.data() + src.address, src.size) &&
               !std::memcmp(storage.get() + src.size, ram.data() + first, span);
    }

    // Only triangle strips with 8/16-bit indices and trailing NOPs. No
    // commands changing state, nested lists or position skip sentinels.
    static Mesh build(Source src, Bytes ram) {
        const auto fields = src.format.fields;
        if (fields < 3 || fields > 6 || !src.size || src.size > MaxList ||
            (src.format.colorOnly() && (src.wide & 2)) ||
            (src.format.skinned && (fields != 4 || (src.wide & 4))) ||
            src.wide >> fields || uint64_t(src.address) + src.size > ram.size())
            return {};
        const unsigned step = src.indexBytes();
        Mesh m;
        m.src = src;
        // Keep the JIT callback stack small, even for large mixed-index lists.
        std::unique_ptr<uint8_t[]> commands(new(std::nothrow) uint8_t[src.size]);
        if (!commands)
            return {};
        std::memcpy(commands.get(), ram.data() + src.address, src.size);
        Bytes bytes{commands.get(), src.size};
        Streams highest{};
        while (!bytes.empty() && bytes.front()) {
            if (bytes.size() < 3 || bytes[0] != 0x98)
                return {};
            const auto count = u16be(bytes.data() + 1);
            // The reference loader probe is limited to 255 vertices. Color
            // strips are private to Metal and can use the full mesh budget.
            if (count < 3 || (!src.format.colorOnly() && count > 255) || count > MaxVertices - m.vertices ||
                count * step > bytes.size() - 3)
                return {};
            ++m.runs;
            m.vertices += count;
            bytes = bytes.subspan(3);
            for (unsigned v = 0; v < count; ++v) {
                const auto indices = indicesOf(bytes.data(), src);
                if (src.format.skinned && (indices[2] % 3 || indices[2] >= skin::Slots * 3))
                    return {};
                if (indices[0] == (src.wide & 1 ? 0xffffu : 0xffu))
                    return {};
                for (unsigned f = 0; f < fields; ++f)
                    highest[f] = std::max(highest[f], indices[f]);
                bytes = bytes.subspan(step);
            }
        }
        if (!m.runs || std::any_of(bytes.begin(), bytes.end(), [](auto b) { return b != 0; }))
            return {};
        m.padding = bytes.size();
        m.first = src.bases[0];
        uint64_t end = 0;
        constexpr Streams width{8, 4, 4, 4, 4, 4};
        for (unsigned i = 0; i < fields; ++i) {
            if (src.format.skinned && i == 2) {
                m.slots = highest[i] / 3 + 1;
                continue;
            }
            m.first = std::min(m.first, src.bases[i]);
            end = std::max(end, uint64_t(src.bases[i]) + highest[i] * strides[i] + width[i]);
        }
        if (end > ram.size() || end - m.first > MaxSpan)
            return {};
        m.span = end - m.first;
        m.strips.reset(new(std::nothrow) Strip[m.runs]);
        m.storage.reset(new(std::nothrow) uint8_t[src.size + m.span + m.vertices * src.format.stride()]);
        if (!m.strips || !m.storage)
            return {};
        auto *list = m.storage.get();
        std::memcpy(list, commands.get(), src.size);
        std::memcpy(list + src.size, ram.data() + m.first, m.span);
        const auto *arrays = list + src.size;
        for (unsigned i = 0; i < fields; ++i)
            src.bases[i] -= m.first;
        auto *dst = list + src.size + m.span;
        for (unsigned r = 0; r < m.runs; ++r) {
            auto &strip = m.strips[r];
            strip.count = u16be(list + 1);
            list += 3;
            for (unsigned v = strip.count; v; --v) {
                convert(indicesOf(list, src), src, arrays, dst, strip, v - 1);
                list += step;
                dst += src.format.stride();
            }
        }
        return m;
    }
};

unsigned checkMetal(const Mesh &mesh);

// The renderer consumes fully expanded EAGL calls. Only the optional
// verification callback may consult the reference texture decoder.
struct Scene;
using CompareLevel = bool (*)(const Image &, unsigned, Bytes, Bytes, Bytes);
struct PipelineStats {
    unsigned builds = 0, hits = 0;
};
PipelineStats pipelineStats();
struct SceneStats {
    unsigned quads = 0, actors = 0, clears = 0, draws = 0, skipped = 0, triangles = 0, meshes = 0, reused = 0;
    unsigned uploads = 0, hits = 0, levels = 0, differences = 0, streamed = 0;
    unsigned colors = 0, arrays = 0, hud = 0, glyphs = 0, immediateMisses = 0;
    unsigned fastQuads = 0, flatFogQuads = 0, replayDraws = 0, changedRGB = 0;
    unsigned generalUs = 0, optimizedUs = 0;
    unsigned historyCopies = 0, historyBlends = 0, comparisons = 0;
    unsigned views = 0, moving = 0, paired = 0, frozenDraws = 0;
};
struct Surface {
    unsigned width, height, samples;
    bool trueColor = false;
    bool operator==(const Surface &) const = default;
};
// Readback preserves all four channels. CompareRGB checks the presentation
// pass against a second submission of the same frame using general shaders.
// Private has no CPU consumer and exposes no destination alpha to the game.
enum class Output { Readback, CompareRGB, Private };
// GR8E69 RenderContext::EndFrame, before the game draws its blur quad.
// Only consecutive private frames can share a previous color attachment.
struct Blur {
    unsigned texture = 0, alpha = 0;
    bool half = false;
    unsigned pixels = 0; // MEM1 address, even when a TAR is reused after SwapShape
};
bool setBlur(Scene &scene, Blur blur);
struct Completions {
    unsigned published = 0, completed = 0, failed = 0, timed = 0, overBudget = 0, peakUs = 0;
    uint64_t totalUs = 0;
};
std::shared_ptr<Scene> makeScene(Surface size, CompareLevel compare = nullptr,
                                 Output output = Output::Readback);
std::shared_ptr<Scene> prepareDisplay(Surface size);
Completions drain(Scene &scene);
// After draining, a CPU-side recording may be open. Its commands have
// not been submitted, so this still reads the last completed frame.
// Test-only readback. Zero selects the real resolve, 1..count select earlier poses.
bool copyResolved(Scene &scene, std::span<uint32_t> pixels, unsigned view = 0);
// Opaque Objective-C handles at the boundary between the MRC backend
// and our ARC renderer. No ownership changes hands at these calls.
void *outputQueue();
bool attachQueue(Scene &scene, void *queue);
// Borrow the finished array until the next submission. Retain it in
// the VI entry before submitting again. Only a released allocation
// from the same scene can become a spare for the next render.
void *rotateOutput(Scene &scene, bool &reused);
bool recycleOutput(Scene &scene, void *image);
std::shared_ptr<TCacheEntry> nativeFrame(const std::shared_ptr<Scene> &scene, const TextureConfig &config,
                                         bool &reused, std::uint64_t &serial);
// Compatibility path for overlapping regions supplies its own spare.
void *exchangeOutput(Scene &scene, void *spare);
bool publishXFB(Scene &scene, TCacheEntry &entry);
void *intermediate(Scene &scene, unsigned index);
struct Remains;
void swapBodies(Scene &scene, std::shared_ptr<Remains> &parked);
void bodyEvent(Remains &r, unsigned pc, unsigned lr, unsigned node);
void bodyFrame(Scene &scene, play::Memory ram, unsigned tick);
void bodyEvent(Scene &scene, unsigned pc, unsigned lr, unsigned node);
bool begin(Scene &scene, unsigned tick = 0, unsigned hz = 0, bool verifyViews = false);
bool clearDepth(Scene &scene);
void rejectImmediate(Scene &scene);
bool encode(Scene &scene, Mesh &mesh, const Draw &draw, Bytes ram, const Skeleton *skin = nullptr,
            const PointLights *points = nullptr);
bool finish(Scene &scene, SceneStats &stats, std::span<uint32_t> pixels, bool preservePrevious = false);

struct Stats {
    unsigned probes = 0, coverage = 0;
    unsigned state = 0, transforms = 0, projected = 0, textured = 0, material = 0;
    unsigned captured = 0, built = 0, reused = 0, submitted = 0, strips = 0;
    unsigned mixed = 0, verified = 0, mismatches = 0, stale = 0, lastReport = 0;
    void report(unsigned tick, bool final = false) {
        if (!final && tick - lastReport < 60)
            return;
        lastReport = tick;
        std::fprintf(stderr, "[eagl-draw] update=%u state=%u transforms=%u projection=%u textures=%u material=%u\n",
                     tick, state, transforms, projected, textured, material);
        std::fprintf(stderr, "[eagl] update=%u captured=%u built=%u reused=%u submitted=%u "
                     "strips=%u verified=%u mismatches=%u stale=%u mixed=%u\n", tick, captured, built,
                     reused, submitted, strips, verified, mismatches, stale, mixed);
    }
};

// At either boundary the CPU may already have queued whole 32-byte
// bursts behind a GP breakpoint. They belong to the previous frame.
struct FifoWindow {
    bool active = false;
    unsigned entering = 0, leaving = 0;
    // The cursor spans frames. A busy particle scene can cross 2^32
    // bursts in one session, including while a signal is queued.
    uint64_t consumed = 0;
    struct Event {
        uint64_t burst;
        unsigned site, argument;
    };
    std::deque<Event> events;
    // The guest flushes after these calls. Associate each signal with
    // the first new burst, after any queued work or blocked display copy.
    void schedule(unsigned pc, unsigned arg, unsigned queued) {
        events.push_back({consumed + queued + 1, pc, arg});
    }
    template<class Deliver> void advance(Deliver deliver) {
        while (!events.empty() && events.front().burst <= consumed) {
            const auto next = events.front();
            events.pop_front();
            deliver(next.site, next.argument);
        }
    }
    static constexpr unsigned Width = 640, Height = 448, Stride = Width * 2;
    static constexpr unsigned Size = Stride * Height;
    // Only whole VI buffers can be exchanged directly. An alias may need
    // partial updates, stitching or a pending write to guest memory.
    template<class Range> static bool exclusive(unsigned address, Range range) {
        for (auto it = range.first; it != range.second; ++it) {
            const auto &entry = *it->second;
            if (entry.OverlapsMemoryRange(address, Size) &&
                (!entry.is_xfb_copy || entry.addr != address || entry.memory_stride != Stride ||
                 entry.size_in_bytes != Size || entry.pending_efb_copy))
                return false;
        }
        return true;
    }
    bool compatible(play::Memory m, unsigned context) const {
        using guest::FrameContext;
        if (!m.contains(context, sizeof(FrameContext)))
            return false;
        return m.number(context + offsetof(FrameContext, width)) == Width &&
               m.number(context + offsetof(FrameContext, height)) == Height &&
               m.contains(m.word(context + offsetof(FrameContext, framebuffer)), Stride * Height);
    }
    void boundary(bool start, unsigned queued) {
        if (start != active) {
            active = start;
            entering = active ? queued : 0;
            leaving = active ? 0 : queued;
        }
    }
    bool skip() {
        ++consumed;
        if (entering) {
            --entering;
            return false;
        }
        if (leaving) {
            --leaving;
            return true;
        }
        return active;
    }
    static constexpr unsigned Line = 32;
    static constexpr int Cost = 6;
    // Called inside the single-threaded CP loop after it admits the
    // current burst. Its normal epilogue advances the last line and
    // wraps at CPEnd. No guest code runs between these pointer updates.
    template<class Registers> unsigned skipBursts(Registers &cp, int &ticks) {
        if (!skip())
            return 0;
        const int budget = ticks;
        ticks -= Cost;
        // Keep queued handoff work and the signal itself scalar. A token
        // or copy must see that burst's pointer before its increment.
        if (!active || ticks < 0 || (!events.empty() && events.front().burst <= consumed))
            return 1;
        constexpr auto relaxed = std::memory_order_relaxed;
        const unsigned distance = cp.CPReadWriteDistance.load(relaxed);
        if (distance < 2 * Line || distance % Line)
            return 1;
        const unsigned read = cp.CPReadPointer.load(relaxed), end = cp.CPEnd.load(relaxed);
        if (read >= end || (read | end) % Line)
            return 1;
        // The caller permits a burst at exactly zero remaining ticks.
        unsigned count = std::min({distance / Line, unsigned(budget / Cost) + 1, (end - read) / Line + 1});
        if (cp.bFF_BPEnable.load(relaxed)) {
            const unsigned stop = cp.CPBreakpoint.load(relaxed);
            if (stop > read && !(stop % Line))
                count = std::min(count, (stop - read) / Line);
        }
        if (!events.empty() && events.front().burst - consumed < count)
            count = unsigned(events.front().burst - consumed);
        const unsigned extra = count - 1;
        if (extra) {
            cp.CPReadPointer.store(read + extra * Line, relaxed);
            cp.CPReadWriteDistance.fetch_sub(extra * Line, relaxed);
            consumed += extra;
            ticks -= int(extra) * Cost;
        }
        return count;
    }
};

inline bool readBlur(play::Memory memory, unsigned context, Blur &out) {
    out = {};
    using guest::FrameContext;
    if (!memory.contains(context, sizeof(FrameContext)))
        return false;
    const auto texture = memory.word(context + offsetof(FrameContext, blurTexture));
    const auto amount = memory.number(context + offsetof(FrameContext, blurAmount));
    if (!texture || !(amount > 0))
        return true;
    // EndFrame calls SetEFBCopy with the source dimensions from the
    // context and the destination dimensions from this TAR's SHAPE.
    const bool half = memory.word(context + offsetof(FrameContext, halfSize)) != 0;
    Layer layer{};
    const auto &img = layer.image;
    if (amount > 1.f || !readImage(memory, texture, layer) || img.format != 4 ||
        memory.number(context + offsetof(FrameContext, width)) != FifoWindow::Width ||
        memory.number(context + offsetof(FrameContext, height)) != FifoWindow::Height ||
        img.width != (FifoWindow::Width >> half) || img.height != (FifoWindow::Height >> half) ||
        !memory.contains(Base + img.address, img.width * img.height * 2))
        return false;
    const auto ready = memory.word(context + offsetof(FrameContext, blurReady));
    out = {texture, ready ? unsigned(amount * 224.f) : 0u, half, Base + img.address};
    return true;
}

// Thread local like the skin palette. Only the originating CPU/FIFO
// thread can claim a mesh. Addresses select candidates, never identity.
struct Cache {
    FifoWindow fifo;
    struct Entry {
        Mesh mesh;
        unsigned tick = 0, pending = 0, prior = 0;
    };
    unsigned last = 0, epoch = 0;
    Stats stats;
    std::shared_ptr<Scene> scene;
    std::shared_ptr<ParticleBatch> particles;
    unsigned recording = 0, actorMisses = 0, particleMisses = 0, meshMisses = 0;
    // A continuous run starts after the last requested still image.
    // Count actual EAGL frame boundaries, independent of VI update frequency.
    struct Stream {
        bool active = false, isolated = false, direct = false;
        uint64_t bursts = 0, batched = 0;
        unsigned outputs = 0, tokens = 0, copiesRequested = 0, finishes = 0;
        unsigned registered = 0;
        unsigned lists = 0, primitives = 0, vertices = 0, submissionsAtStart = 0;
        unsigned copies = 0, blends = 0, levels = 0, comparisons = 0;
        // Check the predicted Metal copy against the actual pre-GX request
        // once, before the display copy. Never add a token to the FIFO.
        unsigned pendingHistory = 0, historyAddress = 0, historyRequests = 0;
        void copyHistory(unsigned address, unsigned clear) {
            if (!pendingHistory || clear || address != pendingHistory) {
                ++failures;
                return;
            }
            historyAddress = address - Base;
            ++historyRequests;
            pendingHistory = 0;
        }
        unsigned views = 0, moving = 0, paired = 0;
        // A frame suppressed on the reference path cannot seed its next
        // blur texture. Keep the native target until the effect releases it.
        bool checkRestore = false, historyLive = false, verifyViews = false;
        unsigned window = 90;
        bool done(unsigned elapsed) const {
            return elapsed >= window && (!checkRestore || !historyLive || elapsed - window >= 120);
        }
        unsigned begun = 0, submitted = 0, failures = 0, draws = 0, triangles = 0;
        unsigned actors = 0, hud = 0, quads = 0, fastQuads = 0, reused = 0, hits = 0;
        unsigned skipped = 0, immediateMisses = 0, differences = 0;
        // A display copy may retire while the CPU writes the next scene.
        // Publish the packet checks at EndFrame with the matching quad count.
        struct PacketChecks {
            unsigned count = 0, errors = 0;
        } writing, submittedPackets;
        void submit(Scene &targetScene) {
            SceneStats s{};
            if (!finish(targetScene, s, {}, direct && outputs < submitted)) {
                ++failures;
                return;
            }
            ++submitted;
            failures += !s.draws || !s.triangles;
            draws += s.draws;
            triangles += s.triangles;
            actors += s.actors;
            hud += s.hud;
            quads += s.quads;
            submittedPackets = writing;
            fastQuads += s.fastQuads;
            reused += s.reused;
            hits += s.hits;
            skipped += s.skipped;
            immediateMisses += s.immediateMisses;
            differences += s.differences;
            levels += s.levels;
            comparisons += s.comparisons;
            historyLive = s.historyCopies != 0;
            copies += s.historyCopies;
            blends += s.historyBlends;
            views += s.views;
            moving += s.moving;
            paired += s.paired;
        }
    } stream;

    // Owned by the CPU thread. The reference decoder cannot resume in
    // the middle of a packet skipped by native rendering. Close the
    // interval at the next safe boundary before taking a snapshot.
    // A live session is driven by RenderContext boundaries. It can span
    // any number of VI updates and can resume after a reference frame.
    struct Live {
        enum Stage { Off, Checking, Playing, Retiring } stage = Off;
        unsigned context = 0, mission = 0, level = 0, cooldown = 0, checked = 0;
        int aspect = 0;
    } live;
    struct PausedBodies {
        std::shared_ptr<Remains> kept;
        Surface surface{};
        unsigned mission = 0, level = 0, restore = 0;
    } pausedBodies;
    unsigned pendingSaves = 0;
    bool deferSave(unsigned slot) {
        if ((!stream.direct && !pendingSaves) || slot >= 32)
            return false;
        pendingSaves |= 1u << slot;
        if (live.stage == Live::Off && stream.direct && last >= recording)
            stream.window = std::min(stream.window, last - recording + 1);
        return true;
    }
    unsigned releaseSaves() {
        if (stream.active || fifo.active || fifo.entering || fifo.leaving || !fifo.events.empty())
            return 0;
        return std::exchange(pendingSaves, 0u);
    }
    // During comparison only, count indexed reference lists even if no
    // EAGL hook recognized the material. Color-only and matrix-indexed
    // (actor) lists are captured separately, outside the mesh bridge.
    struct ListAudit {
        // Compare in submission order, independently of cache replacement.
        // A recorded mesh can leave its bucket before the FIFO reaches it.
        std::deque<std::pair<unsigned, unsigned>> pending;
        unsigned missed = 0;
        void observe(unsigned address, unsigned size) {
            if (pending.empty() || pending.front() != std::pair{address, size})
                ++missed;
            else
                pending.pop_front();
        }
        unsigned differences() const { return missed + pending.size(); }
    } audit;
    unsigned staticDraws = 0;
    static constexpr bool texturedList(unsigned low, unsigned high) {
        return !(low & 1) && (low & 0x5400) == 0x5400 && (high & 2);
    }
    enum class Phase { Idle, Waiting, Drawing, Ready };
    Phase phase = Phase::Idle;
    void frame(unsigned pc, bool depthOnly, Blur blur = {}) {
        if (!recording || !scene)
            return;
        if (pc == BeginFrame) {
            // VI can always land inside a frame. Stop accepting new work
            // at the boundary so the monitor can drain on the next update.
            if (stream.active && stream.done(last - recording))
                return;
            if (stream.active)
                ++stream.begun;
            const unsigned hz = stream.direct && (displayTest() || directPlay()) && play::session ?
                motion::sceneHz(motion::requested(), play::session->displayHz) : 0;
            if (phase == Phase::Waiting && begin(*scene, last, stream.verifyViews ? 60 : hz, stream.verifyViews))
                phase = Phase::Drawing;
            else if (stream.active)
                ++stream.failures;
        } else if (pc == EndFrame && phase == Phase::Drawing) {
            if (stream.active) {
                if (live.stage == Live::Checking || live.stage == Live::Playing) {
                    stream.pendingHistory = blur.pixels;
                    stream.historyAddress = 0;
                }
                if (!setBlur(*scene, blur))
                    ++stream.failures;
                stream.submit(*scene);
                phase = Phase::Waiting;
            } else {
                phase = Phase::Ready;
            }
        } else if (pc == ClearView && phase == Phase::Drawing && depthOnly && !clearDepth(*scene)) {
            ++meshMisses;
        }
    }
    Surface target{};
    static constexpr unsigned Budget = 32 * 1024 * 1024;
    unsigned resident = 0, hand = 0;
    std::array<std::array<Entry, 4>, 1024> table{};
    // Several instances of a mesh can be queued before the FIFO reaches
    // the first. Keep per-instance material and pose data in submission order.
    struct Instance {
        uint64_t serial = 0, next = 0;
        bool valid = false;
        Draw draw;
    };
    std::array<Instance, 1024> instances{};
    // During direct rendering encode consumes the instance immediately.
    // Never leave its pose queued for the next reference draw.
    Instance nativeDraw{};
    uint64_t serial = 0;
    const Draw *current = nullptr;
    Instance &enqueue(Mesh &m) {
        const auto id = ++serial;
        auto &item = instances[id % instances.size()];
        item.serial = id;
        item.next = 0;
        item.valid = false;
        auto &tail = instances[m.lastDraw % instances.size()];
        if (m.lastDraw && tail.serial == m.lastDraw)
            tail.next = id;
        else
            m.firstDraw = id;
        m.lastDraw = id;
        return item;
    }
    const Draw *dequeue(Mesh &m) {
        auto &item = instances[m.firstDraw % instances.size()];
        const bool valid = m.firstDraw && item.serial == m.firstDraw;
        m.firstDraw = valid ? item.next : 0;
        if (!m.firstDraw)
            m.lastDraw = 0;
        return valid && item.valid ? &item.draw : nullptr;
    }

    auto &bucket(uint32_t address) { return table[((address >> 5) * 2654435761u) >> 22]; }

    ~Cache() {
        if (stats.lastReport)
            stats.report(last, true);
    }
    void discard(Entry &entry) {
        resident -= entry.mesh.allocation();
        entry = {};
    }

    void sync(unsigned tick, unsigned generation) {
        // A host pause or aspect change may split a FIFO burst. Preserve
        // the current scene until the next BeginFrame. State loads discard
        // the entire cache alongside the restored video state instead.
        if (live.stage != Live::Off) {
            if (tick)
                last = tick;
            return;
        }
        if (epoch != generation || tick < last) {
            for (auto &set : table)
                for (auto &entry : set)
                    entry = {};
            resident = hand = 0;
            current = nullptr;
            stats = {};
            phase = Phase::Idle;
            recording = 0;
            stream = {};
            // Live restores destroy this cache with the video state.
            // Motion resets on closing Settings must keep the requested
            // slot until a complete reference frame can release it.
            if (!directPlay())
                pendingSaves = 0;
            fifo = {};
            audit = {};
            staticDraws = 0;
            particles.reset();
            scene.reset();
            epoch = generation;
        }
        last = tick;
    }

    // A VI field can split a run of instances before the FIFO consumes
    // even the first one. Preserve one update of pending work in order.
    // Track the two counts separately so a new use cannot revive old poses.
    void advance(Entry &entry) {
        if (last == entry.tick)
            return;
        auto &mesh = entry.mesh;
        if (last - entry.tick == 1 && entry.pending) {
            while (entry.prior && mesh.firstDraw) {
                dequeue(mesh);
                --entry.prior;
            }
            entry.prior = entry.pending;
        } else {
            mesh.firstDraw = mesh.lastDraw = 0;
            entry.prior = 0;
        }
        entry.pending = 0;
        entry.tick = last;
    }

    Mesh *prepare(Source src, Bytes ram) {
        const bool queued = !fifo.active && !src.format.skinned;
        ++stats.captured;
        auto &set = bucket(src.address);
        auto *victim = &set.front();
        for (auto &entry : set) {
            if (entry.mesh.src == src) {
                if (entry.mesh.matches(ram)) {
                    ++stats.reused;
                    advance(entry);
                    entry.pending += queued;
                    return &entry.mesh;
                }
                victim = &entry;
                break;
            }
            if (!entry.mesh.storage || entry.tick < victim->tick)
                victim = &entry;
        }
        auto mesh = Mesh::build(src, ram);
        if (!mesh.storage)
            return nullptr;
        discard(*victim);
        // Rotate through the table only under memory pressure. A missed
        // pending draw is always safe to send through the ordinary FIFO.
        while (resident + mesh.allocation() > Budget) {
            discard(table[hand / 4][hand % 4]);
            hand = (hand + 1) % (4 * table.size());
        }
        resident += mesh.allocation();
        ++stats.built;
        *victim = {std::move(mesh), last, unsigned(queued)};
        return &victim->mesh;
    }

    const Mesh *claim(uint32_t address, unsigned size, Bytes ram) {
        current = nullptr;
        for (auto &entry : bucket(address)) {
            auto &m = entry.mesh;
            if (m.src.format.skinned || m.src.format.colorOnly() || m.src.address != address || m.src.size != size ||
                (!entry.pending && !entry.prior))
                continue;
            advance(entry);
            if (entry.prior)
                --entry.prior;
            else if (entry.pending)
                --entry.pending;
            else
                continue;
            const auto *draw = dequeue(m);
            if (m.matches(ram)) {
                current = draw;
                return &m;
            }
            ++stats.stale;
        }
        return nullptr;
    }

    // Only lists made entirely of strips and trailing NOPs are safe to
    // consume as a unit. Everything else still needs its state commands.
    unsigned bypassList(unsigned address, const uint8_t *data, unsigned size,
                        unsigned indexBytes, Bytes ram) {
        if (address >= Base)
            address -= Base;
        if (!stream.active || !stream.isolated || address >= ram.size() || ram.data() + address != data)
            return 0;
        const auto *mesh = claim(address, size, ram);
        if (!mesh || mesh->src.indexBytes() != indexBytes)
            return 0;
        ++stream.lists;
        stream.vertices += mesh->vertices;
        return mesh->cycles();
    }

    // The last VI can split a list from the call that queued it. Never
    // associate a pose from the suppressed interval with a later draw.
    void clearPending() {
        current = nullptr;
        for (auto &set : table)
            for (auto &entry : set) {
                entry.pending = entry.prior = 0;
                entry.mesh.firstDraw = entry.mesh.lastDraw = 0;
            }
    }
};

inline auto &localCache() {
    static thread_local std::unique_ptr<Cache> instance;
    return instance;
}

// Observe CPU accesses before the backend filters disabled EFB peeks
// and pokes. Leave the original operation intact. An unsupported access
// prevents takeover, or requests release at the next safe boundary.
inline void framebufferAccess(unsigned address, bool write) {
    const auto *s = play::session;
    if (!s)
        return;
    if (s->profiling)
        std::fprintf(stderr, "[eagl-access] update=%u write=%u addr=%u\n",
                     s->logical.load(), unsigned(write), address);
    auto *c = localCache().get();
    if (c && (c->live.stage == Cache::Live::Checking || c->live.stage == Cache::Live::Playing))
        ++c->stream.failures;
}

// VI can observe Start in the middle of a scene. Finish its geometry,
// glyphs and EndFrame under the owner chosen at BeginFrame. The next
// BeginFrame checks the current guest state before admitting any draws.
inline bool captureGameplay(const Session &s) {
    if (s.single && s.logical && !s.pausedView)
        return true;
    const auto &c = localCache();
    return c && c->phase == Cache::Phase::Drawing &&
           (c->live.stage == Cache::Live::Checking || c->live.stage == Cache::Live::Playing);
}

// Only an isolated verification replay can arm the per-thread switch.
// Ordinary gameplay and FIFO preprocessing always keep their original path.
inline Cache *isolatedStream() {
    if (mode() != Mode::Verify)
        return nullptr;
    auto *cache = localCache().get();
    return cache && cache->stream.active && cache->stream.isolated &&
           !cache->stream.direct ? cache : nullptr;
}

// Only used for unusual overlapping copies that need the full cache path.
inline thread_local Cache *publishing = nullptr;
// Call sites in EndFrame, WaitForDrawsToComplete and the optional debug-token path.
constexpr unsigned CopyTexture = 0x801dd3e0; // GetEFBAsTAR, immediately before GXCopyTex
constexpr unsigned DrawSync = 0x801db9f4, CopyDisplay = 0x801dba14;
constexpr unsigned DrawDone = 0x801dcc68, DebugToken = 0x801dc954;
constexpr bool transport(unsigned pc) {
    return pc == CopyTexture || pc == DrawSync || pc == CopyDisplay || pc == DrawDone || pc == DebugToken;
}

unsigned queuedBursts();
void signal(unsigned pc, unsigned arg);
template<class Registers> bool skipBursts(Registers &cp, int &ticks) {
    if (!sceneReplay())
        return false;
    auto *cache = localCache().get();
    if (!cache)
        return false;
    const auto count = cache->fifo.skipBursts(cp, ticks);
    if (!count)
        return false;
    cache->stream.bursts += count;
    cache->stream.batched += count - 1;
    cache->fifo.advance(signal);
    return true;
}

inline void captureMaterial(const Session *s, uint8_t *ramData, unsigned sp, unsigned pc, unsigned transform) {
    // Skinned draws remain on the existing gameplay path. Sample their
    // pre-upload parameters only when producing the independent scene.
    auto &cache = localCache();
    if (actorMethod(pc) && (!cache || cache->phase != Cache::Phase::Drawing))
        return;
    auto src = read({ramData}, sp, method(pc));
    if (actorMethod(pc)) {
        cache->sync(s->logical, s->motionEpoch);
        if (cache->phase != Cache::Phase::Drawing)
            return;
        const Bytes ram{ramData, 0x1800000};
        // Skin matrices and lights change per instance. Only cache the
        // immutable geometry after comparing the list and attribute bytes.
        // Keep the reference replay independent of this optimization.
        Mesh fresh;
        Mesh *mesh = &fresh;
        if (cache->fifo.active)
            mesh = cache->prepare(src, ram);
        else
            fresh = Mesh::build(src, ram);
        Skeleton skeleton{};
        Draw draw{};
        if (!mesh || !mesh->storage ||
            !actorState({ramData}, sp + PCodeStackOffset, pc, mesh->slots, skeleton, draw))
            ++cache->actorMisses;
        else {
            draw.motionOwner = actorOwner({ramData}, sp);
            encode(*cache->scene, *mesh, draw, ram, &skeleton);
        }
        return;
    }
    if (!src.size) {
        if (cache && cache->phase == Cache::Phase::Drawing)
            ++cache->meshMisses;
        return;
    }
    if (!cache)
        cache.reset(new(std::nothrow) Cache);
    if (!cache)
        return;
    cache->sync(s->logical, s->motionEpoch);
    if (mode() == Mode::Verify && cache->phase == Cache::Phase::Drawing && !cache->stream.active)
        cache->audit.pending.emplace_back(src.address, src.size);
    auto *mesh = cache->prepare(src, {ramData, 0x1800000});
    auto &stats = cache->stats;
    if (mesh) {
        auto &item = cache->fifo.active ? cache->nativeDraw : cache->enqueue(*mesh);
        item.draw = {};
        item.valid = drawState({ramData}, sp + PCodeStackOffset, pc, src.format.fields,
                               src.format.signedPosition, item.draw);
        if (!item.valid && cache->phase == Cache::Phase::Drawing)
            ++cache->meshMisses;
        if (item.valid) {
            ++stats.state;
            if (cache->phase == Cache::Phase::Drawing) {
                const bool lit = item.draw.block == 4 && src.format.signedPosition && !cameraFade(pc);
                const play::Memory m{ramData};
                Skeleton lights{};
                const bool local = pointMaterial(item.draw);
                const unsigned params = m.word(sp + PCodeStackOffset + offsetof(guest::PCode, parameters));
                PointLights points;
                if (src.format.signedPosition)
                    modelIdentity(m, sp, transform, item.draw);
                if ((lit && !objectLights(m, params, lights)) ||
                    (local && !pointLights(m, params, item.draw, points)))
                    ++cache->meshMisses;
                else
                    encode(*cache->scene, *mesh, item.draw, {m.ram, 0x1800000},
                           lit ? &lights : nullptr, local ? &points : nullptr);
            }
        }
    } else if (cache->phase == Cache::Phase::Drawing) {
        ++cache->meshMisses;
    }
    if (mesh && mode() == Mode::Verify && !stats.coverage && stats.probes < 3 &&
        mesh->vertices >= 16) {
        ++stats.probes;
        mesh->probePixels = checkMetal(*mesh);
        std::fprintf(stderr, "[eagl-metal] update=%u vertices=%u strips=%u pixels=%u\n",
                     cache->last, mesh->vertices, mesh->runs, mesh->probePixels);
    }
    if (s->profiling || mode() == Mode::Verify)
        cache->stats.report(cache->last);
}

// Five rigid materials return from ProcessPCode into static chunks.
// Observe the same expanded parameters as the JIT hook without changing
// the dispatch ranges or skipping the game's original method.
constexpr bool staticMaterial(unsigned pc) {
    return pc == 0x801ce110 || pc == 0x801cfab4 || pc == 0x801d1340 ||
           pc == RigidFade1 || pc == RigidFade2;
}
template<class Guest> void captureStatic(const Guest &cpu) {
    const auto *s = play::session;
    if (mode() == Mode::Off || !s || !captureGameplay(*s) ||
        !cpu.ram || cpu.ram_size < 0x1800000 || cpu.exception || !staticMaterial(cpu.pc))
        return;
    captureMaterial(s, cpu.ram, cpu.gpr[1], cpu.pc, cpu.gpr[27]);
    auto &cache = localCache();
    if (cache && cache->phase == Cache::Phase::Drawing)
        ++cache->staticDraws;
}

// Observe routed instructions directly. Static caller-local branches can
// skip the dispatch loop, and a queued removal can fail the membership check.
constexpr unsigned BodyRemove = 0x80146e9c, BodyUnlink = 0x801473d8;
constexpr unsigned BodyVolume = 0x80072954, BodyDestroy = 0x80070774;
inline bool persistentBodies() {
    static const bool enabled = [] {
        const auto *v = std::getenv("RISING_SUN_PERSISTENT_BODIES");
        return v ? std::string_view(v) == "1" : play::session && play::session->persistentBodies;
    }();
    return enabled;
}
constexpr bool bodyBoundary(unsigned pc) {
    return pc == BodyRemove || pc == BodyUnlink || pc == BodyVolume || pc == BodyDestroy;
}
constexpr unsigned bodyRegister(unsigned pc, unsigned lr) {
    if (pc == BodyUnlink)
        return 28; // RemoveNode_now has cleared both scene links
    if (pc == BodyRemove && (lr == 0x800a55f0 || lr == 0x8012af6c))
        return 4; // MarkForDestruction or BSGO_Soldier::Destroy
    if (pc == BodyVolume && (lr == 0x800c5c60 || lr == 0x800c571c || lr == 0x800c4d9c))
        return 3; // primary volume on insertion, eviction or ReleaseAll
    if (pc == BodyDestroy && lr == 0x800c5e28)
        return 3; // cancelled request returning its compartment to the pool
    return 0;
}
template<class System> void captureBody(System *system, unsigned pc) {
    const auto &cpu = system->GetPPCState();
    const auto lr = cpu.spr[8]; // SPR_LR
    const auto reg = bodyRegister(pc, lr);
    if (!reg || cpu.m_enable_dcache || cpu.Exceptions)
        return;
    auto *c = localCache().get();
    if (c && c->live.stage == Cache::Live::Playing && c->scene)
        bodyEvent(*c->scene, pc, lr, cpu.gpr[reg]);
    else if (c && c->pausedBodies.kept)
        bodyEvent(*c->pausedBodies.kept, pc, lr, cpu.gpr[reg]);
}

void liveBoundary(Session &s, play::Memory ram, unsigned context);
template<class System> void capture(System *system, unsigned pc) {
    auto *s = play::session;
    if (!s)
        return;
    const bool playing = captureGameplay(*s);
    if (!playing && !directPlay())
        return;
    auto &cpu = system->GetPPCState();
    auto &memory = system->GetMemory();
    if (memory.GetRamSizeReal() < 0x1800000 || cpu.m_enable_dcache || cpu.Exceptions)
        return;
    if (directPlay() && pc == BeginFrame)
        liveBoundary(*s, {memory.GetRAM()}, cpu.gpr[3]);
    // The field callback can report the pause menu between EndFrame
    // and its display copy. The outstanding signals must still fire.
    if (transport(pc)) {
        auto *c = localCache().get();
        if (c && (c->live.stage == Cache::Live::Checking || c->live.stage == Cache::Live::Playing)) {
            if (pc == CopyTexture)
                c->stream.copyHistory(cpu.gpr[3], cpu.gpr[4]);
            if (pc == CopyDisplay && c->stream.pendingHistory)
                ++c->stream.failures;
        }
        if (pc == CopyTexture)
            return;
        if (c && c->fifo.active && c->stream.direct) {
            if (pc == CopyDisplay &&
                !play::Memory::contains(cpu.gpr[3], FifoWindow::Stride * FifoWindow::Height)) {
                ++c->stream.failures;
                return;
            }
            c->stream.tokens += pc == DrawSync;
            c->stream.copiesRequested += pc == CopyDisplay;
            c->stream.finishes += pc == DrawDone;
            c->fifo.schedule(pc, cpu.gpr[3], queuedBursts());
        }
        return;
    }
    if (!playing && !(pc == EndFrame && localCache() && localCache()->fifo.active))
        return;
    if (boundary(pc)) {
        auto &cache = localCache();
        if (pc == BeginFrame && !directPlay() && cache && (cache->fifo.active || cache->stream.direct)) {
            const bool start = cache->stream.direct && !cache->stream.done(s->logical - cache->recording) &&
                               cache->fifo.compatible({memory.GetRAM()}, cpu.gpr[3]);
            if (start != cache->fifo.active) {
                const auto queued = queuedBursts();
                std::fprintf(stderr, "[eagl-fifo] begin=%d queued=%u update=%u\n", start, queued, s->logical.load());
                cache->fifo.boundary(start, queued);
                if (start)
                    cache->stream.submissionsAtStart = cache->stats.submitted;
            }
        }
        if (cache && cache->recording && cache->live.stage != Cache::Live::Retiring) {
            cache->sync(s->logical, s->motionEpoch);
            play::Memory m{memory.GetRAM()};
            const auto v = cpu.gpr[3];
            Blur blur;
            if (pc == EndFrame && cache->stream.active && cache->phase == Cache::Phase::Drawing &&
                !readBlur(m, v, blur))
                ++cache->stream.failures;
            using guest::Viewport;
            constexpr unsigned clearBytes = offsetof(Viewport, fullScreen) + sizeof(Viewport::fullScreen);
            cache->frame(pc, pc == ClearView && cpu.gpr[4] == 2 && m.contains(v, clearBytes) &&
                          v == currentView(m) && m.word(v + offsetof(Viewport, fullScreen)), blur);
        }
        return;
    }
    captureMaterial(s, memory.GetRAM(), cpu.gpr[1], pc, cpu.gpr[27]);
}
} // namespace enhanced::eagl

namespace VertexLoaderManager {
uint32_t SubmitEagl(uint32_t address, const uint8_t *data, uint32_t size);
}
