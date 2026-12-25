"""Test the same Metal kernel Enhanced binds, without game content."""

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / ".build/deps/ModernGekko/vendor/dolphin/Source/Core"


class MediaTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "darwin" and (CORE / "VideoBackends/Metal/MRCHelpers.h").exists(),
                         "Requires macOS and the bootstrapped Metal headers")
    def test_bicubic_pixels_and_resource_reuse(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "media"
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "runtime", "-I", CORE, "-framework", "Metal",
                            "-framework", "Foundation", Path(__file__).with_name("media.mm"),
                            "-o", binary], check=True)
            result = subprocess.run([binary])
            if result.returncode == 77:
                self.skipTest("No Metal device")
            result.check_returncode()
