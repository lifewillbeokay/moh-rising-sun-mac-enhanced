"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

import subprocess

from tests.native_fixture import NativeFixture, case


class NavigationTests(NativeFixture):
    source = "navigation.cpp"

    test_legacy_and_flex_trigger_positions_at_memory_boundaries = case("trigger-layouts")
    test_ai_layout_big_endian_prefixes_and_write_ranges = case("layout-bounds")
    test_buddy_expiry_cooldown_and_bounded_retry = case("contact")
    test_aim_dwell_occlusion_and_safe_sidestep = case("yield")
    test_aim_sidestep_requires_progress_and_retries_only_once = case("yield-progress")
    test_mounted_handoff_cancels_without_changing_game_orders = case("mounted-handoff")
    test_buddy_stays_on_clear_side_and_checks_mounted_landing_again_after_pan = case("aimed-landing")

    def test_ai_audit_controls(self) -> None:
        # The C++ fixture asserts the controls. Run it directly for the observations.
        subprocess.run([self.exe, "ai-audit"], check=True, stdout=subprocess.DEVNULL)

    test_buddy_session_and_actor_guards = case("buddy-guards")
    test_buddy_follows_through_a_doorway_without_changing_distances = case("doorway")
    test_buddy_requires_a_connected_route_and_respects_orders = case("doorway-guards")
    test_buddy_ignores_fresh_contact_through_a_solid_obstacle = case("shielded-contact")
    test_companion_retreat_completion_and_follow_deceleration = case("follow-arrival")
    test_companion_movement_combat_and_checkpoint_guards = case("follow-guards")
    test_buddy_turns_to_heard_gunfire_on_foot_and_mounted = case("gunfire-attention")
    test_buddy_respects_scripted_turns_cover_and_invalid_reports = case("gunfire-guards")
    test_cover_uses_combat_radius_before_follow_score = case("cover-zone")
    test_only_unreachable_enemy_gunfire_investigations = case("investigation")
    test_disengaged_companion_remembering_an_enemy = case("lost-sight")
    test_unreachable_last_seen_pursuit_preserves_live_tracking = case("pursuit")
    test_mounted_sightline_yield_preserves_cover_and_script_orders = case("mounted-yield")
    test_mounted_buddy_declines_distant_rifle_chase_without_changing_target = case("mounted-chase")
    test_rifle_advances_respect_arrival_range = case("advance")
    test_moving_player_active_walk_and_script_guards = case("pursuit-guards")
    test_door_height_and_clearance = case("retreat")
    test_progress_steering_and_retry = case("recovery")
    test_missing_ground_preserves_deadlines_and_resumes_steering = case("ground-recovery")
    test_owner_retreat_and_linked_cell_clearance = case("path-clearance")
    test_horizontal_arrival_and_oscillation = case("horizontal-arrival")
    test_clearance_along_steps_and_squad_reservations = case("crowd")
    test_solid_pass_through_and_blocked_sides = case("barriers")
    test_detour_torso_height_on_slopes_and_scaled_soldiers = case("torso-clearance")
    test_raised_obstacles_at_selection_handoff_and_return = case("torso-movement")
    test_stalled_ramp_corner_turn_and_guards = case("ramp")
    test_stalled_enemy_passes_narrow_post_without_reversing_at_both_rates = case("narrow-post")
    test_mirrored_swept_obstacles_at_both_rates = case("mirrored")
    test_steer_around_obstacle = case("obstacle")
    test_translated_continuations = NativeFixture.check_module
    test_network_registry_direction_cycles_and_short_records = case("network-records")
    test_reachable_crossings_and_locked_routes = case("routes")
    test_dispatch_and_session_guards = case("guards")
