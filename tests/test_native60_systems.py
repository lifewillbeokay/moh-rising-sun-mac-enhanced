"""Native timing guards and optional GR8E69 translated clock comparisons."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class Native60SystemsTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.exe = Path(tmp.name) / "native60-systems"
        self.src = Path(__file__).resolve().with_name("native60_systems.cpp")

    def test_cadence_and_dispatch_guards(self):
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        self.src, "-o", self.exe], check=True)
        subprocess.run([self.exe], check=True)

    def test_translated_ai_script_animation_and_physics_clocks(self):
        build = self.src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated timing")
        core = build / "deps/ModernGekko/vendor/dolphin"
        subprocess.run(["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
                        "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
                        "-I", core / "GXRuntime/include", self.src, "-o", self.exe], check=True)
        subprocess.run([self.exe, module], check=True)
