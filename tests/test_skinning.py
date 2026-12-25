"""Exercise synthetic EAGL records and the native Metal vertex path."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CORE = ROOT / ".build/deps/ModernGekko/vendor/dolphin/Source/Core"


class SkinningTests(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "darwin" and (CORE / "VideoBackends/Metal/MRCHelpers.h").exists(),
                         "Requires macOS and the bootstrapped Metal headers")
    def test_palette_capture_gpu_skinning_and_replay(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "skinning"
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "runtime", "-I", CORE, "-framework", "Metal",
                            "-framework", "Foundation", Path(__file__).with_name("skinning.mm"),
                            "-o", binary], check=True)
            env = {k: v for k, v in os.environ.items() if not k.startswith("RISING_SUN_")}
            for flag in ("RISING_SUN_NO_NATIVE_RENDERER", "RISING_SUN_NO_NATIVE_SKINNING"):
                subprocess.run([binary, "disabled"], env={**env, flag: "1"}, check=True)
            result = subprocess.run([binary], env=env)
            if result.returncode == 77:
                self.skipTest("No Metal device")
            result.check_returncode()
