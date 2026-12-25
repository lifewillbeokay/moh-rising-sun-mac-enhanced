"""Run standalone with --bench for paired dispatch and register timings."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
OPT_OUT = "RISING_SUN_NO_DISPATCH_OPT"


def run_dispatch(bench=False):
    with tempfile.TemporaryDirectory() as temp:
        binary = Path(temp) / "dispatch"
        subprocess.run(["c++", "-std=c++17", "-O3", "-fno-strict-aliasing", "-Wall", "-Werror",
                        "-I", ROOT / "runtime", ROOT / "tests/dispatch.cpp", "-o", binary], check=True)
        env = dict(os.environ)
        env.pop(OPT_OUT, None)
        subprocess.run([binary, *(["--bench"] if bench else [])], env=env, check=True)
        subprocess.run([binary], env={**env, OPT_OUT: "1"}, check=True)


class DispatchTests(unittest.TestCase):
    def test_verified_lookup_and_paired_registers(self):
        run_dispatch()


if __name__ == "__main__":
    if sys.argv[1:] == ["--bench"]:
        run_dispatch(bench=True)
    else:
        unittest.main()
