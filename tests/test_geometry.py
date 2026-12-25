"""Exercise persistent Metal geometry with synthetic vertices and indices."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / ".build/deps/ModernGekko/vendor/dolphin/Source/Core"


@unittest.skipUnless(sys.platform == "darwin" and (CORE / "VideoBackends/Metal/MRCHelpers.h").exists(),
                     "Requires macOS and the bootstrapped Metal headers")
class GeometryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.exe = Path(temp.name) / "geometry"
        subprocess.run(["c++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I", ROOT / "runtime", "-I", CORE, "-framework", "Metal",
                        "-framework", "Foundation", Path(__file__).with_name("geometry.mm"),
                        "-o", cls.exe], check=True)

    def exercise(self, mode, **options):
        env = dict(os.environ)
        for name in ("RISING_SUN_NO_NATIVE_RENDERER", "RISING_SUN_NO_NATIVE_GEOMETRY"):
            env.pop(name, None)
        result = subprocess.run([self.exe, mode], env=dict(env, **options))
        if result.returncode == 77:
            self.skipTest("No Metal device")
        result.check_returncode()

    def test_geometry_toggles(self):
        self.exercise("off", RISING_SUN_NO_NATIVE_RENDERER="1")
        self.exercise("off", RISING_SUN_NO_NATIVE_GEOMETRY="1")

    def test_native_streams_alignment_collision_restore_and_fallback(self):
        self.exercise("streams")

    def test_resident_page_replacement_and_range_checks(self):
        self.exercise("eviction")

    def test_render_nonzero_offsets_and_replay_after_reset(self):
        self.exercise("render")
