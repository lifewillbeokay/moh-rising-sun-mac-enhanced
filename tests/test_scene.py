"""Exercise independent Metal scene submission, timing, synchronization and fallback."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / ".build/deps/ModernGekko/vendor/dolphin/Source/Core"


class NativeSceneTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "darwin" and (CORE / "VideoBackends/Metal/MRCHelpers.h").exists(),
                         "Requires macOS and the bootstrapped Metal headers")
    def test_native_scene_submission_and_pacing(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "scene"
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "runtime", "-I", CORE, "-framework", "Metal",
                            "-framework", "Foundation", "-framework", "QuartzCore", Path(__file__).with_name("scene.mm"),
                            "-o", binary], check=True)
            result = subprocess.run([binary], timeout=30)
            if result.returncode == 77:
                self.skipTest("No Metal device")
            result.check_returncode()
            subprocess.run([binary], env={**os.environ, "RISING_SUN_NO_NATIVE_RENDERER": "1"}, check=True, timeout=30)
