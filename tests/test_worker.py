"""Compile the production rule against a synthetic CPU and memory image."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class WorkerTest(unittest.TestCase):
    def test_guard(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "test-worker"
            src = Path(__file__).with_name("worker.cpp")
            subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", exe], check=True
            )
            subprocess.run([exe], check=True)
