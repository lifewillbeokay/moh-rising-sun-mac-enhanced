// SPDX-License-Identifier: GPL-3.0-or-later
#include "SkinMetal.hpp"
#include <bit>
#include <cassert>
#include <limits>
#include <string>

using namespace enhanced;
using namespace enhanced::skin;

// Metal copies small vertex constants synchronously. Inspect the packet as
// the replay encoder sees it, including unaligned offsets after other draws.
@interface SkinEncoder : NSObject {
@public
    Packet packet;
}
@end
@implementation SkinEncoder
- (void)setVertexBytes:(const void *)bytes length:(NSUInteger)len atIndex:(NSUInteger)index {
    assert(index == 3 && len == sizeof(packet));
    std::memcpy(&packet, bytes, len);
}
@end

namespace {
constexpr Matrix identity{{{1,0,0,0}, {0,1,0,0}, {0,0,1,0}, {0,0,0,1}}};
constexpr Matrix rotate{{{0,1,0,0}, {-1,0,0,0}, {0,0,1,0}, {0,0,0,1}}};
constexpr unsigned records = 0x80002000, model = records + 64, palette = model + 64;

struct System {
    std::vector<unsigned char> ram = std::vector<unsigned char>(0x1800000);
    play::Memory mem{ram.data()};
    uint32_t gpr[32]{}, Exceptions = 0;
    bool m_enable_dcache = false;
    uint32_t m_fifo_cpu_base = 0x80, m_fifo_cpu_end = 0x160, m_fifo_cpu_write_pointer = 0xa0;
    unsigned char gather[32]{};
    unsigned char *gather_pipe_base_ptr = gather, *gather_pipe_ptr = gather + 17;
    System &GetPPCState() { return *this; }
    System &GetMemory() { return *this; }
    System &GetProcessorInterface() { return *this; }
    uint32_t GetRamSizeReal() { return ram.size(); }
    unsigned char *GetRAM() { return ram.data(); }

    void put(uint32_t address, Matrix m) {
        for (auto &row : m)
            for (float value : row) {
                mem.put(address, value);
                address += 4;
            }
    }

    System() {
        const auto params = 0x80001000;
        gpr[27] = 0x80000800;
        mem.putWord(gpr[27], params);
        mem.putWord(params + 12, palette);
        mem.putWord(params + 16, 2);
        mem.putWord(params + 20, records);
        mem.putWord(params + 28, model);
        gpr[3] = records + 32;
        gpr[4] = 0xcc008000;
        gpr[5] = palette;
        gpr[6] = model;
        put(model, rotate);
        for (unsigned i = 0; i < 4; ++i) {
            auto bone = identity;
            bone[0][3] = .25f * i;
            bone[1][3] = -.125f * i;
            put(palette + 64 * i, bone);
        }
        // One rigid influence and one set of three, including the low
        // mantissa bytes that double as bone indices.
        mem.put(records, 1);
        mem.putWord(records + 16, 0x3e800001);
        mem.putWord(records + 20, 0x3f000002);
        mem.putWord(records + 24, 0x3e800003);
    }

    VertexShaderConstants submit(float x) {
        VertexShaderConstants v{};
        unsigned char fifo[RecordBytes * 2]{};
        for (unsigned i = 0; i < 2; ++i) {
            auto *b = fifo + i * RecordBytes;
            b[0] = b[53] = 0x10;
            b[2] = 11;
            b[4] = 12 * i;
            b[55] = 8;
            b[56] = 4;
            b[57] = 9 * i;
            for (unsigned j = 0; j < 3; ++j) {
                auto &row = v.transformmatrices[3*i+j];
                for (unsigned k = 0; k < 3; ++k)
                    v.normalmatrices[3*i+j][k] = row[k] = rotate[k][j];
                row[3] = i ? Row{x,.5f,0,0}[j] : 0;
                for (unsigned k = 0; k < 4; ++k) {
                    auto word = __builtin_bswap32(std::bit_cast<uint32_t>(row[k]));
                    std::memcpy(b + 5 + 16*j + 4*k, &word, 4);
                }
                std::memcpy(b + 58 + 12*j, b + 5 + 16*j, 12);
            }
        }
        // A wrapped upload with 17 bytes still in the gather line.
        constexpr auto prefix = sizeof(fifo) - 32 - 17;
        std::memcpy(ram.data() + 0x180 - prefix, fifo, prefix);
        std::memcpy(ram.data() + 0x80, fifo + prefix, 32);
        std::memcpy(gather, fifo + prefix + 32, 17);
        capture(this);
        return v;
    }
};

VertexShaderConstants exercise(Session &session) {
    System sys;
    Packet input{};
    assert(unpack(sys.mem, records, 2, palette, model, input));
    assert(input.count == 2 && input.blended == 1);
    assert(input.slots[1].weights[0] > .25f && input.slots[1].bones[2][0][3] == .75f);
    assert(!unpack(sys.mem, records, Slots + 1, palette, model, input));
    assert(!unpack(sys.mem, records, 2, 0x817fffc0, model, input));
    assert(!unpack(sys.mem, records, 2, palette, model + 1, input));
    sys.mem.putWord(records + 4, 3);
    assert(unpack(sys.mem, records, 2, palette, model, input));
    assert(input.blended == 2 && input.slots[0].weights[3] == 1);
    sys.mem.putWord(records + 4, 0);
    sys.mem.put(records + 16, .05f);
    assert(!unpack(sys.mem, records, 2, palette, model, input));
    sys.mem.putWord(records + 16, 0x3e800001);
    sys.mem.put(model, std::numeric_limits<float>::quiet_NaN());
    assert(!unpack(sys.mem, records, 2, palette, model, input));
    sys.put(model, rotate);
    unsigned char raw[RecordBytes]{};
    assert(!tail(sys.ram.data(), 128, 160, 128, sys.gather, 0, raw, sizeof(raw)));
    assert(!tail(sys.ram.data(), 128, 384, 128, sys.gather, 32, raw, sizeof(raw)));
    assert(!tail(sys.ram.data(), 128, 0x1800000, 128, sys.gather, 0, raw, sizeof(raw)));

    play::session = &session;
    session.logical = 6;
    sys.submit(.125f);
    assert(queue.count == 0);
    session.single = true;
    sys.Exceptions = 1;
    sys.submit(.125f);
    assert(queue.count == 0);
    sys.Exceptions = 0;
    auto v = sys.submit(.125f);
    assert(queue.find(v) && !queue.find(v)->tween);
    ++session.logical;
    v = sys.submit(.25f);
    auto p = queue.find(v);
    assert(p && p->tween && p->previous[3][3] == .125f);
    auto stale = v;
    stale.normalmatrices[4][0] += 1;
    assert(!queue.find(stale));
    stale = v;
    stale.transformmatrices[3][3] += 1;
    assert(!queue.find(stale));
    sys.gather[0] ^= 1;
    capture(&sys);
    assert(queue.rejected == 1 && queue.count == 2);
    Queue &q = queue;
    auto history = q.history;
    auto copy = q.entries[1];
    history.advance(copy, 7);
    assert(!copy.input.tween); // old pose already paired
    copy.rows[3][3] += 20;
    history.advance(copy, 8);
    assert(!copy.input.tween); // discontinuity
    auto encoder = [SkinEncoder new];
    bind((id)encoder, v, 3);
    assert(current == p && interpolated());
    assert(encoder->packet.count == 2 && encoder->packet.fraction == 1);
    std::vector<unsigned char> storage{42};
    assert(record(storage) == 1 && storage.size() == 1 + sizeof(Packet));
    assert(!std::memcmp(storage.data() + 1, p, sizeof(Packet)));
    bind((id)encoder, stale, 3);
    assert(current == &empty && !interpolated() && !encoder->packet.count);
    replay((id)encoder, storage.data() + 1, .75f);
    assert(encoder->packet.fraction == .75f && encoder->packet.previous[3][3] == .125f);
    replay((id)encoder, storage.data() + 1, std::numeric_limits<float>::quiet_NaN());
    assert(encoder->packet.fraction == 1 && !std::memcmp(storage.data() + 1, p, sizeof(Packet)));
    [encoder release];
    session.pausedView = true;
    bind(nil, v, 3);
    assert(current == &empty && !interpolated());
    session.pausedView = false;
    return v;
}

void metal(id<MTLDevice> device, VertexShaderConstants &v) {
    Library library;
    auto two = library.compile(device, 2);
    auto three = library.compile(device, 3);
    assert(two && three && two != three);
    assert(!library.match(device, std::string(9976, 'x')));
    auto desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = two;
    MTLRenderPipelineReflection *reflection = nil;
    NSError *error = nil;
    unsigned attempts = 0;
    auto result = pipeline(desc, three, reflection, error, [&]() -> id<MTLRenderPipelineState> {
        ++attempts;
        assert(desc.vertexFunction == (attempts == 1 ? three : two));
        if (attempts == 1)
            error = [NSError errorWithDomain:@"test" code:1 userInfo:nil];
        else
            assert(!error);
        return nil;
    });
    assert(!result && attempts == 2 && desc.vertexFunction == two);
    [desc release];

    // Probe the same vertex routines in a compute kernel so both skinned
    // coordinates and lighting can be compared before raster quantization.
    auto program = std::string(source) + R"metal(
kernel void check(constant float4 *v [[buffer(0)]], constant Packet *p [[buffer(1)]],
                  device float4 *result [[buffer(2)]]) {
    In in;
    in.position = float4(.125f, 0, 0, 1);
    in.index = uint4(3);
    in.normal = float3(1,0,0);
    in.uv = float2(.5f, .25f);
    result[0] = skinRows(p[0], 3)[0];
    result[1] = run(in, v, p[0], 2).position;
    result[2] = run(in, v, p[0], 2).tint;
    result[3] = run(in, v, p[0], 3).tint;
    result[4] = run(in, v, p[1], 3).position;
    result[5] = run(in, v, p[2], 3).position;
    result[6] = run(in, v, p[3], 3).position;
    result[7] = float4(run(in, v, p[0], 2).tex, 0);
    in.index = uint4(0);
    result[8] = run(in, v, p[0], 2).position;
}
)metal";
    auto lib = MRCTransfer([device newLibraryWithSource:[NSString stringWithUTF8String:program.c_str()]
                                                options:nil error:&error]);
    if (!lib)
        std::fprintf(stderr, "%s\n", error.localizedDescription.UTF8String);
    assert(lib);
    auto fn = MRCTransfer([lib newFunctionWithName:@"check"]);
    auto shader = MRCTransfer([device newComputePipelineStateWithFunction:fn error:&error]);
    assert(shader);
    v.projection = identity;
    v.pixelcentercorrection = {1e-8f, -1e-8f, 1, 0};
    v.materials[2] = {255,255,255,255};
    for (unsigned i = 0; i < 3; ++i) {
        v.lights[i].pos = {.25f,100,0,1};
        v.lights[i].color[0] = 64 >> i;
        v.texmatrices[i] = v.posttransformmatrices[61+i] = identity[i];
    }
    Packet packets[4]{};
    packets[0] = packets[1] = packets[2] = *queue.find(v);
    packets[1].fraction = .5f;
    packets[2].slots[1].bones[0][0][3] += 100;
    auto uniforms = MRCTransfer([device newBufferWithBytes:&v length:sizeof(v) options:MTLResourceStorageModeShared]);
    auto data = MRCTransfer([device newBufferWithBytes:packets length:sizeof(packets) options:MTLResourceStorageModeShared]);
    auto out = MRCTransfer([device newBufferWithLength:9 * sizeof(Row) options:MTLResourceStorageModeShared]);
    auto commands = MRCTransfer([device newCommandQueue]);
    auto cmd = [commands commandBuffer];
    auto enc = [cmd computeCommandEncoder];
    [enc setComputePipelineState:shader];
    [enc setBuffer:uniforms offset:0 atIndex:0];
    [enc setBuffer:data offset:0 atIndex:1];
    [enc setBuffer:out offset:0 atIndex:2];
    [enc dispatchThreadgroups:MTLSizeMake(1,1,1) threadsPerThreadgroup:MTLSizeMake(1,1,1)];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    assert(cmd.status == MTLCommandBufferStatusCompleted);
    auto r = static_cast<const Row *>([out contents]);
    auto near = [](float a, float b) { return std::abs(a - b) < 1.e-5f; };
    assert(near(r[0][1], -1) && near(r[0][3], .25f));
    assert(near(r[1][0], .25f) && near(r[1][1], .625f));
    assert(near(r[2][0], 95.f/255) && near(r[3][0], 111.f/255));
    assert(near(r[4][0], .1875f)); // midpoint between successive poses
    assert(near(r[5][1], .625f) && near(r[6][1], .625f)); // corrupt and missing packets
    assert(near(r[7][0], .5f) && near(r[7][1], .25f));
    assert(near(r[8][0], 0) && near(r[8][1], .125f));
}
} // namespace

int main(int argc, char **) {
    if (argc > 1)
        return enabled() ? 1 : 0;
    assert(enabled());
    Session session;
    auto v = exercise(session);
    @autoreleasepool {
        auto device = MRCTransfer(MTLCreateSystemDefaultDevice());
        if (!device)
            return 77;
        metal(device, v);
    }
    queue.sync(session.logical, ++session.motionEpoch);
    assert(!queue.find(v));
    play::session = nullptr;
}
