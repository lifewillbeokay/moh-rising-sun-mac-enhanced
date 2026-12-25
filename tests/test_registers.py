"""Exercise the built Mac host and optionally compare with a local game module."""

from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

HOST = Path(__file__).resolve().parents[1] / ".build" / "host"
MODULE = HOST.parent / "module" / "gGR8E69_recomp.dylib"
CORE = HOST.parent / "deps" / "ModernGekko" / "vendor" / "dolphin"

PROBE = r"""
#include <cassert>
#include <cstring>
#include <random>
#include "DispatchMemory.hpp"
#include "Core/PowerPC/PowerPC.h"
#include "Core/PowerPC/StaticRecomp/StaticRecompCore.h"

// No cache services in this standalone test. Use the core's friend test seam.
PowerPC::InstructionCache::~InstructionCache() = default;
namespace StaticRecompLockstep {
class StaticRecompLockstepVerifier {
public:
    static void copy(const CPUState& s, PowerPC::PowerPCState& ppc) {
        StaticRecompCore::SetPPCStateFromGuestState(s, ppc);
    }
};
}

int main() {
    static PowerPC::PowerPCState ppc{};
    enhanced::dispatch::active = true;
    std::mt19937 random(0x470081);
    constexpr u64 bits[] = {0, 0x8000000000000000ull, 1, 0x7ff0000000000000ull,
                            0xfff0000000000000ull, 0x7ff8000000000023ull, 0x7ff0000000000001ull};
    for (unsigned n = 0; n < 4096; ++n) {
        CPUState s{}, m_guest{};
        for (auto& word : s.gpr) word = random();
        for (auto& word : s.sr) word = random();
        for (auto& word : s.gqr) word = random();
        for (auto lanes : {s.fpr, s.ps1}) {
            for (unsigned i = 0; i < 32; ++i) {
                const u64 v = i < std::size(bits)
                    ? bits[(i + n + (lanes == s.ps1)) % std::size(bits)]
                    : (u64(random()) << 32) | random();
                std::memcpy(&lanes[i], &v, sizeof(v));
            }
        }
        s.pc = random();
        s.cr = random();
        s.xer = random() & 0xe000ff7fu; // implemented XER bits
        s.reserve_addr = random();
        s.reserve_valid = (n & 1) != 0;
        StaticRecompLockstep::StaticRecompLockstepVerifier::copy(s, ppc);
        // REGISTER_READS
        assert(m_guest.pc == s.pc && ppc.npc == s.pc);
        assert(m_guest.cr == s.cr && m_guest.xer == s.xer);
        assert(ppc.reserve_address == s.reserve_addr && ppc.reserve == s.reserve_valid);
        for (unsigned i = 0; i < 32; ++i) {
            assert(!std::memcmp(&ppc.ps[i].ps0, &s.fpr[i], sizeof(u64)));
            assert(!std::memcmp(&ppc.ps[i].ps1, &s.ps1[i], sizeof(u64)));
        }
        auto same = [](auto& a, auto& b) { return !std::memcmp(a, b, sizeof(a)); };
        assert(same(s.gpr, m_guest.gpr) && same(s.sr, m_guest.sr) && same(s.gqr, m_guest.gqr));
        assert(same(s.fpr, m_guest.fpr) && same(s.ps1, m_guest.ps1));
    }
}
"""


EMITTER = r"""
#include "Dispatch.hpp"
#include "Common/MemoryUtil.h"
#include "Core/PowerPC/JitArm64/JitArm64_RegCache.h"
#include <cassert>
using namespace Arm64Gen;

static unsigned calls, last;
static u32 StaticRecompShouldYieldAt(u32 pc) {
    ++calls;
    last = pc;
    return (pc >> 2) & 1;
}

struct Probe : ARM64XEmitter {
    bool profile;
    bool IsProfilingEnabled() const { return profile; }
    void emit(bool enable_debugging) {
        static_assert(DISPATCHER_PC == ARM64Reg::W26);
        STP(IndexType::Pre, ARM64Reg::X26, ARM64Reg::X30, ARM64Reg::SP, -16);
        MOV(DISPATCHER_PC, ARM64Reg::W0);
        // YIELD_CHECK
        LDP(IndexType::Post, ARM64Reg::X26, ARM64Reg::X30, ARM64Reg::SP, 16);
        RET();
        FlushIcache();
    }
};

int main() {
    using namespace enhanced::dispatch;
    auto *mem = static_cast<u8*>(Common::AllocateExecutableMemory(16384));
    assert(mem);
    Probe probe;
    for (unsigned mode = 0; mode < 4; ++mode) {
        enabled = mode != 1;
        active = false;
        probe.profile = mode == 2;
        {
            Common::ScopedJITPageWriteAndNoExecute write;
            probe.SetCodePtr(mem, mem + 16384);
            probe.emit(mode == 3);
        }
        auto check = [&](u32 pc) {
            const auto before = calls;
            const auto value = reinterpret_cast<u32(*)(u32)>(mem)(pc);
            if (!mode && active && routed(pc))
                assert(calls == before && !value);
            else
                assert(calls == before + 1 && last == pc && value == ((pc >> 2) & 1));
        };
        for (bool on : {false, true}) {
            active = on;
            for (u32 pc = 0x800356a0; pc < 0x802946a0; pc += 4) check(pc);
            for (u32 pc : {0u, 1u, 0x1fffffffu, 0x70000000u, 0x90000000u, 0xffffffffu}) check(pc);
        }
    }
    Common::FreeMemoryPages(mem, 16384);
}
"""


@unittest.skipUnless((HOST / "build.ninja").is_file(), "Build the Mac host to test register transfers")
class RegisterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.commands = subprocess.check_output(
            ["ninja", "-t", "commands", "RisingSun"], cwd=HOST, text=True
        ).splitlines()

    def command(self, name):
        line, = (s for s in self.commands if s.endswith("/" + name) and " -c " in s)
        return shlex.split(line)

    def test_native_yield_check(self):
        # Use the actual patched emitter with a counting callback. Change
        # activation after code generation, as happens at module startup.
        if not (HOST / "vendor/dolphin/Source/Core/Common/libcommon.a").is_file():
            self.skipTest("Build the Mac host libraries first")
        cmd = self.command("enhanced_JitAsm.cpp")
        src = Path(cmd[-1]).read_text()
        check = src[src.index("const bool fast_yield ="):src.index("// Write the PC back before")]
        link, = (s for s in self.commands if " -o classic/RisingSun " in s)
        libraries = shlex.split(link[link.index("vendor/dolphin/Source/Core/Common/libcommon.a"):]
                                .split(" && ")[0])
        with tempfile.TemporaryDirectory() as directory:
            test = Path(directory) / "yield.cpp"
            test.write_text(EMITTER.replace("// YIELD_CHECK", check))
            exe = test.with_suffix("")
            subprocess.run([*cmd[:cmd.index("-MD")], "-UNDEBUG", test, *libraries, "-o", exe],
                           cwd=HOST, check=True)
            subprocess.run([exe], check=True)

    @unittest.skipUnless(MODULE.is_file(), "Build the translated module to check interrupt helpers")
    def test_interrupt_dispatch_matches_module(self):
        # The synthetic cases in enhanced.cpp also run on hosts without game data.
        with tempfile.TemporaryDirectory() as directory:
            test = Path(directory) / "interrupts.cpp"
            test.write_text(r"""
#include "StaticRecompABI.h"
#include "Interrupts.hpp"
#include <cassert>
#include <cstring>
#include <dlfcn.h>
#include <random>
#include <vector>

int main(int argc, char** argv) {
    assert(argc == 2);
    auto lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    assert(lib);
    auto get = reinterpret_cast<StaticRecompGetModuleFn>(dlsym(lib, "staticrecomp_get_module"));
    assert(get);
    const auto *module = get();
    assert(module && module->abi_version == STATICRECOMP_ABI_VERSION);
    assert(module->cpu_abi_version == GXRUNTIME_CPU_ABI_VERSION);
    assert(module->cpu_state_size == sizeof(CPUState));
    assert(!std::strcmp(module->game_id, "GR8E69"));
    // Confirm the shipped module really selects the compact layout.
    constexpr unsigned base = 0x80000000, ram = 24 * 1024 * 1024;
    std::vector<int> table(ram / 4, -1);
    for (unsigned i = 0; i < module->num_chunk_ranges; ++i) {
        const auto &range = module->chunk_ranges[i];
        assert(range.start >= base && range.start < range.end && range.end <= base + ram);
        std::fill(table.begin() + (range.start - base) / 4, table.begin() + (range.end - base) / 4, i);
    }
    assert(enhanced::dispatch::route(*module, table));
    assert(enhanced::dispatch::compactLayout(table, ram, module->num_chunk_ranges) ==
           enhanced::dispatch::optimize);
    enhanced::dispatch::active = true;
    std::mt19937 rng(0x80257798);
    for (auto pc : {0x80257798u, 0x802577acu, 0x802577c0u}) {
        for (unsigned n = 0; n < 8192; ++n) {
            CPUState a{}, b{};
            a.pc = pc;
            a.lr = 0x80100000 | (rng() & 0xfffff);
            a.cr = rng();
            a.xer = rng();
            a.msr = rng();
            a.ctr = rng();
            a.timebase = rng();
            for (auto &v : a.gpr) v = rng();
            if (n % 3 == 0) a.gpr[3] = 0;
            std::memcpy(&b, &a, sizeof(a));
            assert(module->dispatch(&a, pc));
            assert(enhanced::interrupts::handle(b));
            assert(!std::memcmp(&a, &b, sizeof(a)));
        }
    }
    dlclose(lib);
}
""")
            exe = test.with_suffix("")
            subprocess.run(["c++", "-std=c++17", "-O3", "-I", HOST.parents[1] / "runtime",
                            "-I", CORE / "Source/Core/Core/PowerPC/StaticRecomp",
                            "-I", CORE / "GXRuntime/include", test, "-o", exe], check=True)
            subprocess.run([exe, MODULE], check=True)

    def test_release_round_trip(self):
        sync = self.command("enhanced_StaticRecompCore_Sync.cpp")
        objects = [HOST / c[c.index("-o") + 1] for c in (sync, self.command("ConditionRegister.cpp"))]
        if not all(p.is_file() for p in objects):
            self.skipTest("Host configured but object files have not been built")
        # Exercise the pinned SyncIn register reads without booting the scheduler.
        src = Path(sync[-1]).read_text()
        reads = src[src.index("std::memcpy(m_guest.gpr"):src.index("// Dolphin materializes TB")]
        flags = sync[:sync.index("-MD")]
        with tempfile.TemporaryDirectory() as directory:
            test = Path(directory) / "registers.cpp"
            test.write_text(PROBE.replace("// REGISTER_READS", reads))
            exe = test.with_suffix("")
            subprocess.run([*flags, "-UNDEBUG", test, *objects, "-Wl,-dead_strip", "-o", exe],
                           cwd=HOST, check=True)
            subprocess.run([exe], check=True)
