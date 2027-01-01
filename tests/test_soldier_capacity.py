"""Exercise the Enhanced capacity hooks on synthetic GR8E69 memory."""

from tests.native_fixture import NativeFixture, case


class SoldierCapacityTests(NativeFixture):
    source = "soldier_capacity.cpp"

    test_cold_setup_grows_all_three_pools_before_publishing = case("cold")
    test_restored_capacity_and_quick_restart_follow_guest_storage = case("restores")
    test_modes_dispatch_and_reserve_arguments = case("guards")
    test_short_arena_partial_setup_and_live_pools_stay_at_original_limit = case("partial")
