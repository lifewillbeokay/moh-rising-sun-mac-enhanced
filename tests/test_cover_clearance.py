"""Cover selection on synthetic guest memory and optional translated game continuations."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class CoverClearanceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.src = Path(__file__).resolve().with_name("cover_clearance.cpp")
        cls.exe = Path(tmp.name) / "cover-clearance"
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", cls.src, "-o", cls.exe],
            check=True,
        )

    def test_ally_and_enemy_adjusted_cover_target(self):
        subprocess.run([self.exe, "choices"], check=True)

    def test_standing_crouching_and_scaled_soldiers(self):
        subprocess.run([self.exe, "posture"], check=True)

    def test_preserve_scripts_occupied_cover_and_classic(self):
        subprocess.run([self.exe, "guards"], check=True)

    def test_translated_search_preserves_previous_best(self):
        build = self.src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated return paths")
        core = build / "deps/ModernGekko/vendor/dolphin"
        exe = self.exe.with_name("cover-module")
        subprocess.run(
            ["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
             "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
             "-I", core / "GXRuntime/include", self.src, "-o", exe],
            check=True,
        )
        subprocess.run([exe, module], check=True)
