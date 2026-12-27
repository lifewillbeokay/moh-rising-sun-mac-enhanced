"""Native solo timing and equal-duration replay guards."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class Native60Tests(unittest.TestCase):
    def test_waits_and_replay(self):
        with tempfile.TemporaryDirectory() as directory:
            exe = Path(directory) / "native60"
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            Path(__file__).with_name("native60.cpp"), "-o", exe], check=True)
            subprocess.run([exe], check=True)
