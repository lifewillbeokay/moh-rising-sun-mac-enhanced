# SPDX-License-Identifier: GPL-3.0-or-later
import os
import subprocess

from tests.native_fixture import NativeFixture


class BatchTests(NativeFixture):
    source = "batch.cpp"
    flags = ("-O2",)

    def test_matrix_upload_and_vertex_stream(self) -> None:
        env = os.environ.copy()
        env.pop("RISING_SUN_NO_BATCH_OPT", None)
        subprocess.run([self.exe], check=True, env=env)
        self.exercise("off", RISING_SUN_NO_BATCH_OPT="1")
