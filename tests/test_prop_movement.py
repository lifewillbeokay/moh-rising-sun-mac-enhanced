"""Exercise player and soldier collisions against compound prop shapes."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class PropMovementTests(unittest.TestCase):
    def run_check(self, *extra, args=()):
        source = Path(__file__).with_name("prop_movement.cpp")
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / "prop_movement"
            subprocess.run(
                ["c++", "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", *extra, source, "-o", exe],
                check=True,
            )
            subprocess.run([exe, *args], check=True)

    def test_approach_gap_side_floor_and_original_fallback(self):
        self.run_check()

    def test_translated_volume_dispatch_and_contact_lifetime(self):
        build = Path(__file__).resolve().parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to exercise the original collision routines")
        core = build / "deps/ModernGekko/vendor/dolphin"
        self.run_check(
            "-DCHECK_GAME_MODULE",
            "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
            "-I", core / "GXRuntime/include",
            args=(module,),
        )
