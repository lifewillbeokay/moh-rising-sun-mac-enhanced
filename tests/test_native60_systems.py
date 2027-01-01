"""Native timing guards and optional GR8E69 translated clock comparisons."""

from tests.native_fixture import NativeFixture, case


class Native60SystemsTests(NativeFixture):
    source = "native60_systems.cpp"

    test_cadence_and_dispatch_guards = case()
    test_translated_ai_script_animation_and_physics_clocks = NativeFixture.check_module
