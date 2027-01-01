"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

from tests.native_fixture import NativeFixture, case


class ScoringTests(NativeFixture):
    source = "scoring.cpp"

    test_hit_registration_and_independent_targets = case("registration")
    test_accuracy_across_pellet_schedules_and_restore = case("accuracy")
    test_translated_hit_location_accuracy_medals_and_rollup = NativeFixture.check_module
    test_dispatch_and_session_guards = case("guards")
