"""Exercise player and soldier collisions against compound prop shapes."""

from tests.native_fixture import NativeFixture, case


class PropMovementTests(NativeFixture):
    source = "prop_movement.cpp"
    flags = ("-O1",)

    test_approach_gap_side_floor_and_original_fallback = case()
    test_translated_volume_dispatch_and_contact_lifetime = NativeFixture.check_module
