"""Check Enhanced CPU shortcuts, optionally against the locally built game module."""

from pathlib import Path
import subprocess
import tempfile
import unittest

SOURCE = Path(__file__).resolve().with_name("native.cpp")
BUILD = SOURCE.parents[1] / ".build"
MODULE = BUILD / "module/gGR8E69_recomp.dylib"
CORE = BUILD / "deps/ModernGekko/vendor/dolphin"


def compile_test(binary, translated=False):
    args = ["c++", "-std=c++17", "-O3", "-Wall", "-Wextra", "-Werror"]
    if translated:
        args += ["-DCHECK_GAME_MODULE", "-I", CORE / "Source/Core/Core/PowerPC/StaticRecomp",
                 "-I", CORE / "GXRuntime/include"]
    subprocess.run([*args, SOURCE, "-o", binary], check=True)


class NativeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "native"
        compile_test(cls.binary)

    def test_system_time_interrupt_boundaries_and_overflow(self):
        subprocess.run([self.binary, "time"], check=True)

    def test_camera_position_axes_stack_and_paired_registers(self):
        subprocess.run([self.binary, "camera"], check=True)

    def test_memory_fill_yields_and_store_limits(self):
        subprocess.run([self.binary, "fill"], check=True)

    def test_engine_action_chain_and_disconnected_controller(self):
        subprocess.run([self.binary, "action"], check=True)

    def test_engine_trigger_positions_and_dynamic_handoff(self):
        subprocess.run([self.binary, "position"], check=True)

    def test_fallback_keeps_guest_state_and_memory_untouched(self):
        subprocess.run([self.binary, "guards"], check=True)

    @unittest.skipUnless(MODULE.is_file(), "Build the game module to compare dispatch results")
    def test_translated_state_and_ram(self):
        binary = self.binary.with_name("translated")
        compile_test(binary, translated=True)
        subprocess.run([binary, MODULE], check=True)


if __name__ == "__main__":
    import sys

    if sys.argv[1:] == ["--benchmark"]:
        if not MODULE.is_file():
            sys.exit("Build the game module to run the benchmark")
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / "native"
            compile_test(exe, translated=True)
            subprocess.run([exe, MODULE, "--benchmark"], check=True)
    else:
        unittest.main()
