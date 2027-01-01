"""Cover selection on synthetic guest memory and optional translated game continuations."""

from tests.native_fixture import NativeFixture, case


class CoverClearanceTests(NativeFixture):
    source = "cover_clearance.cpp"

    test_ally_and_enemy_adjusted_cover_target = case("choices")
    test_standing_crouching_and_scaled_soldiers = case("posture")
    test_preserve_scripts_occupied_cover_and_classic = case("guards")
    test_translated_search_preserves_previous_best = NativeFixture.check_module
