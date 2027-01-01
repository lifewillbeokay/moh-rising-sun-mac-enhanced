"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

from tests.native_fixture import NativeFixture, case


class BehaviorTests(NativeFixture):
    source = "behavior.cpp"

    test_delayed_sound_context_and_source_lifetime = case("hearing")
    test_sound_pool_layout_and_event_ownership = case("events")
    test_close_unsuppressed_player_gunfire = case("gunfire")
    test_gun_relative_distance = case("gunner")
    test_hotel_tank_arrival_and_marker_range = case("arrival")
    test_hotel_tank_location_aim_and_guards = case("tank")
    test_buddy_zone_order_duplicates_and_restore = case("zones")
    test_translated_continuations = NativeFixture.check_module
    test_dispatch_and_session_guards = case("guards")
