# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BatchTests(unittest.TestCase):
    def test_matrix_upload_and_vertex_stream(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "batch"
            subprocess.run(["c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                            "-Iruntime", "tests/batch.cpp", "-o", exe], cwd=ROOT, check=True)
            env = os.environ.copy()
            env.pop("RISING_SUN_NO_BATCH_OPT", None)
            subprocess.run([exe], check=True, env=env)
            subprocess.run([exe, "off"], check=True, env=dict(env, RISING_SUN_NO_BATCH_OPT="1"))
