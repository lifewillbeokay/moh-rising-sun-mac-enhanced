"""Native solo timing and equal-duration replay guards."""

from tests.native_fixture import NativeFixture, case


class Native60Tests(NativeFixture):
    source = "native60.cpp"

    test_waits_and_replay = case()
