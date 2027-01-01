"""Run standalone with --bench for paired dispatch and register timings."""

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

if __package__:
    from .native_fixture import build
else:
    from native_fixture import build

OPT_OUT = "RISING_SUN_NO_DISPATCH_OPT"


def run_dispatch(bench: bool = False) -> None:
    with tempfile.TemporaryDirectory() as temp:
        binary = Path(temp) / "dispatch"
        build(binary, "dispatch.cpp", "-O3", "-fno-strict-aliasing")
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
