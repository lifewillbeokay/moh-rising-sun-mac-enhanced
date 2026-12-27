"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class NavigationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "navigation"
        src = Path(__file__).with_name("navigation.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", cls.binary], check=True
        )

    def test_legacy_and_flex_trigger_positions_at_memory_boundaries(self):
        subprocess.run([self.binary, "trigger-layouts"], check=True)

    def test_ai_layout_big_endian_prefixes_and_write_ranges(self):
        subprocess.run([self.binary, "layout-bounds"], check=True)

    def test_buddy_expiry_cooldown_and_bounded_retry(self):
        subprocess.run([self.binary, "contact"], check=True)

    def test_aim_dwell_occlusion_and_safe_sidestep(self):
        subprocess.run([self.binary, "yield"], check=True)

    def test_aim_sidestep_requires_progress_and_retries_only_once(self):
        subprocess.run([self.binary, "yield-progress"], check=True)

    def test_mounted_handoff_cancels_without_changing_game_orders(self):
        subprocess.run([self.binary, "mounted-handoff"], check=True)

    def test_buddy_stays_on_clear_side_and_checks_mounted_landing_again_after_pan(self):
        subprocess.run([self.binary, "aimed-landing"], check=True)

    def test_ai_audit_controls(self):
        # The C++ fixture asserts the controls. Run it directly for the observations.
        subprocess.run([self.binary, "ai-audit"], check=True, stdout=subprocess.DEVNULL)

    def test_buddy_session_and_actor_guards(self):
        subprocess.run([self.binary, "buddy-guards"], check=True)

    def test_buddy_follows_through_a_doorway_without_changing_distances(self):
        subprocess.run([self.binary, "doorway"], check=True)

    def test_buddy_requires_a_connected_route_and_respects_orders(self):
        subprocess.run([self.binary, "doorway-guards"], check=True)

    def test_buddy_ignores_fresh_contact_through_a_solid_obstacle(self):
        subprocess.run([self.binary, "shielded-contact"], check=True)

    def test_companion_retreat_completion_and_follow_deceleration(self):
        subprocess.run([self.binary, "follow-arrival"], check=True)

    def test_companion_movement_combat_and_checkpoint_guards(self):
        subprocess.run([self.binary, "follow-guards"], check=True)

    def test_buddy_turns_to_heard_gunfire_on_foot_and_mounted(self):
        subprocess.run([self.binary, "gunfire-attention"], check=True)

    def test_buddy_respects_scripted_turns_cover_and_invalid_reports(self):
        subprocess.run([self.binary, "gunfire-guards"], check=True)

    def test_cover_uses_combat_radius_before_follow_score(self):
        subprocess.run([self.binary, "cover-zone"], check=True)

    def test_only_unreachable_enemy_gunfire_investigations(self):
        subprocess.run([self.binary, "investigation"], check=True)

    def test_disengaged_companion_remembering_an_enemy(self):
        subprocess.run([self.binary, "lost-sight"], check=True)

    def test_unreachable_last_seen_pursuit_preserves_live_tracking(self):
        subprocess.run([self.binary, "pursuit"], check=True)

    def test_mounted_sightline_yield_preserves_cover_and_script_orders(self):
        subprocess.run([self.binary, "mounted-yield"], check=True)

    def test_mounted_buddy_declines_distant_rifle_chase_without_changing_target(self):
        subprocess.run([self.binary, "mounted-chase"], check=True)

    def test_rifle_advances_respect_arrival_range(self):
        subprocess.run([self.binary, "advance"], check=True)

    def test_moving_player_active_walk_and_script_guards(self):
        subprocess.run([self.binary, "pursuit-guards"], check=True)

    def test_door_height_and_clearance(self):
        subprocess.run([self.binary, "retreat"], check=True)

    def test_progress_steering_and_retry(self):
        subprocess.run([self.binary, "recovery"], check=True)

    def test_missing_ground_preserves_deadlines_and_resumes_steering(self):
        subprocess.run([self.binary, "ground-recovery"], check=True)

    def test_owner_retreat_and_linked_cell_clearance(self):
        subprocess.run([self.binary, "path-clearance"], check=True)

    def test_horizontal_arrival_and_oscillation(self):
        subprocess.run([self.binary, "horizontal-arrival"], check=True)

    def test_clearance_along_steps_and_squad_reservations(self):
        subprocess.run([self.binary, "crowd"], check=True)

    def test_solid_pass_through_and_blocked_sides(self):
        subprocess.run([self.binary, "barriers"], check=True)

    def test_detour_torso_height_on_slopes_and_scaled_soldiers(self):
        subprocess.run([self.binary, "torso-clearance"], check=True)

    def test_raised_obstacles_at_selection_handoff_and_return(self):
        subprocess.run([self.binary, "torso-movement"], check=True)

    def test_stalled_ramp_corner_turn_and_guards(self):
        subprocess.run([self.binary, "ramp"], check=True)

    def test_stalled_enemy_passes_narrow_post_without_reversing_at_both_rates(self):
        subprocess.run([self.binary, "narrow-post"], check=True)

    def test_mirrored_swept_obstacles_at_both_rates(self):
        subprocess.run([self.binary, "mirrored"], check=True)

    def test_steer_around_obstacle(self):
        subprocess.run([self.binary, "obstacle"], check=True)

    def test_translated_continuations(self):
        src = Path(__file__).resolve().with_name("navigation.cpp")
        build = src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated return paths")
        core = build / "deps/ModernGekko/vendor/dolphin"
        exe = self.binary.with_name("navigation-module")
        subprocess.run(
            ["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
             "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
             "-I", core / "GXRuntime/include", src, "-o", exe], check=True
        )
        subprocess.run([exe, module], check=True)

    def test_network_registry_direction_cycles_and_short_records(self):
        subprocess.run([self.binary, "network-records"], check=True)

    def test_reachable_crossings_and_locked_routes(self):
        subprocess.run([self.binary, "routes"], check=True)

    def test_dispatch_and_session_guards(self):
        subprocess.run([self.binary, "guards"], check=True)
