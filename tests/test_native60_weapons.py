"""Exercise weapon timing in synthetic guest memory and optional local US game module."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class Native60WeaponTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.exe = Path(tmp.name) / "native60-weapons"
        self.src = Path(__file__).resolve().with_name("native60_weapons.cpp")

    def test_automatic_mount_reload_and_guards(self):
        subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        self.src, "-o", self.exe], check=True)
        subprocess.run([self.exe], check=True)

    def test_translated_cadence_recoil_and_damage(self):
        build = self.src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated weapon timing")
        core = build / "deps/ModernGekko/vendor/dolphin"
        subprocess.run(["c++", "-std=c++17", "-O2", "-DCHECK_GAME_MODULE",
                        "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
                        "-I", core / "GXRuntime/include", self.src, "-o", self.exe], check=True)
        subprocess.run([self.exe, module], check=True)
