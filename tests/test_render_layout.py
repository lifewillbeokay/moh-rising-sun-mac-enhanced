"""Exercise GR8E69 render layouts at the MEM1 boundary without a GPU."""

from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]

# Keep the fixture independent of the layout descriptions and memory writers.
FIXTURE = r"""
#include "EaglParticles.hpp"
#include <cassert>
#include <vector>

using namespace enhanced::eagl;

int main() {
    constexpr unsigned end = 0x81800000;
    // The 3x4 host pose is the transpose of the first three guest columns.
    constexpr unsigned cells[3][4] = {{0, 16, 32, 48}, {4, 20, 36, 52}, {8, 24, 40, 56}};
    for (unsigned i = 0; i < 3; ++i)
        for (unsigned j = 0; j < 4; ++j)
            assert(guest::GlobalView + guest::viewCell(i, j) == 0x803ff1f4 + cells[i][j]);
    std::vector<unsigned char> ram(0x1800000);
    const enhanced::play::Memory mem{ram.data()};
    const auto put = [&](unsigned address, unsigned value) {
        for (unsigned i = 0; i < 4; ++i)
            ram.at(address - 0x80000000 + i) = value >> (24 - 8 * i);
    };

    // The last legal stack frame holds eight bytes before the PCode record.
    constexpr unsigned sp = end - 200, params = 0x80001000;
    put(sp + 8, params);
    put(sp + 20, 3);
    put(sp + 48, 0x80002000);
    put(sp + 52, 64);
    put(sp + 128, 1);
    put(sp + 144, 1);
    put(params + 36, 0x80003000);
    put(params + 44, 0x80004000);
    put(params + 52, 0x80005000);
    put(params + 60, 0x80006000);
    auto source = read(mem, sp, {4, true});
    assert(source.address == 0x2000 && source.size == 64 && source.wide == 10);
    assert(source.bases[1] == 0x5000 && source.bases[2] == 0x4000);
    assert(!read(mem, sp + 4, {4, true}).size);
    put(sp + 196, 1);
    assert(!read(mem, sp, {4, true}).size);

    // The active viewport needs only its observed 424-byte prefix.
    std::fill(ram.end() - 424, ram.end(), 0);
    constexpr unsigned view = end - 424, context = 0x80007000, fog = 0x80008000;
    put(0x802d2a4c, view);
    put(view + 12, context);
    put(view + 344, 0x3f800000);
    put(view + 364, 0x40000000);
    put(view + 400, 0xbf800000);
    put(view + 408, 1);
    Projection lens{};
    assert(perspective(mem, lens) && lens[0] == 1 && lens[2] == 2);
    put(0x802d2a4c, view + 4);
    put(view + 412, 1);
    assert(!currentView(mem));
    put(0x802d2a4c, view);

    constexpr unsigned state = 0x80009000;
    put(context, fog);
    put(fog, 1);
    put(fog + 4, 0x40800000);
    put(fog + 8, 0x41000000);
    put(fog + 12, 2);
    put(fog + 16, 0x01234567);
    put(state, 0x98);
    put(state + 40, 2);
    put(state + 44, 1);
    put(state + 52, 1);
    Draw draw{};
    assert(renderState(mem, state, draw, false, true));
    assert(draw.cull == 2 && draw.writeDepth && draw.fog && draw.fogRGBA == 0x01234567);
    assert(draw.fogStart == 4 && draw.fogEnd == 8);
    put(end - 56, 0x98);
    assert(!renderState(mem, end - 56, draw));

    // Move the viewport before placing a short emitter at the memory limit.
    std::copy(ram.end() - 424, ram.end(), ram.begin() + 0xa000);
    put(0x802d2a4c, 0x8000a000);
    constexpr unsigned def = 0x8000b000, tar = 0x8000c000, shape = 0x8000d000;
    put(0x802c1c04, state);
    put(def + 16, tar);
    put(tar + 4, shape);
    put(tar + 8, 1);
    put(tar + 12, 9);
    put(tar + 16, 2);
    put(tar + 24, 0xbf000000);
    put(tar + 28, 2);
    put(tar + 32, 1);
    put(tar + 44, 0x900c07);
    put(tar + 48, 0x681);
    put(tar + 68, 0x800);
    put(tar + 72, 0x700);
    put(tar + 76, 0x00c80000);
    put(tar + 84, 1);
    put(shape, 0x19000000);
    put(shape + 4, 0x00080004);
    put(shape + 12, 0x10000000);
    put(shape + 16, 32);
    ParticleBatch batch;
    put(end - 4, def);
    assert(batch.start(mem, end - 324) && batch.draw.birth == 0);
    const auto &layer = batch.draw.layers[0];
    assert(layer.image.address == 0xd020 && layer.image.palette == 0xe000);
    assert(layer.image.colors == 200 && layer.image.paletteFormat == 2);
    assert(layer.sampler.u == 2 && layer.sampler.v == 1 && layer.sampler.bias == -.5f);
    assert(!batch.start(mem, end - 320));
    put(end - 16, def);
    put(end - 4, 0x3fa00000);
    assert(batch.start(mem, end - 336) && batch.draw.birth == 0x3fa00000);
    put(shape + 16, 64);
    assert(!batch.start(mem, end - 336));
}
"""


class RenderLayoutTests(unittest.TestCase):
    def test_big_endian_fields_and_truncated_records(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "render-layout"
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "runtime", "-x", "c++", "-", "-o", binary],
                           input=FIXTURE, text=True, check=True)
            subprocess.run([binary], check=True)
