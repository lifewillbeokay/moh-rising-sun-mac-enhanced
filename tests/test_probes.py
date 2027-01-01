"""Exercise Enhanced collision query hooks on synthetic geometry."""

from tests.native_fixture import NativeFixture, case


class CollisionProbeTests(NativeFixture):
    source = "probes.cpp"

    test_lower_ray_range_and_floor_guard = case("rays")
    test_nearest_hit_across_world_and_prop = case("mixed")
    test_enemy_muzzle_recovery_and_ownership_guards = case("muzzle")
    test_player_impacts_follow_launch_ray_and_ignore_stale_shots = case("player-impact")
    test_dispatch_and_session_guards = case("guards")
    test_translated_game_probes = NativeFixture.check_module
