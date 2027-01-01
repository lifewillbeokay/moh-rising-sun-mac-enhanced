"""Compile the production rule against a synthetic CPU and memory image."""

from tests.native_fixture import NativeFixture, case


class WorkerTest(NativeFixture):
    source = "worker.cpp"

    test_guard = case()
