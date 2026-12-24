"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class ScoringTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "scoring"
        src = Path(__file__).with_name("scoring.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", cls.binary], check=True
        )

    def test_hit_registration_and_independent_targets(self):
        subprocess.run([self.binary, "registration"], check=True)

    def test_accuracy_across_pellet_schedules_and_restore(self):
        subprocess.run([self.binary, "accuracy"], check=True)

    def test_translated_hit_location_accuracy_medals_and_rollup(self):
        src = Path(__file__).resolve().with_name("scoring.cpp")
        build = src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated return paths")
        core = build / "deps/ModernGekko/vendor/dolphin"
        exe = self.binary.with_name("scoring-module")
        subprocess.run(
            ["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
             "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
             "-I", core / "GXRuntime/include", src, "-o", exe], check=True
        )
        subprocess.run([exe, module], check=True)

    def test_dispatch_and_session_guards(self):
        subprocess.run([self.binary, "guards"], check=True)
