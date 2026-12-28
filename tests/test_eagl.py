"""Pre-GX mesh, isolated Metal coverage and checkpoint comparison tests."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from scripts import verify_eagl as verify

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(sys.platform == "darwin", "Requires Metal")
class EaglTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.exe = Path(temp.name) / "eagl"
        subprocess.run(["c++", "-std=c++20", "-O2", "-fobjc-arc", "-Wall", "-Wextra", "-Werror",
                        "-I", ROOT / "runtime", "-framework", "Metal", "-framework", "Foundation",
                        ROOT / "tests/eagl.mm", ROOT / "tests/eagl_transport.mm",
                        ROOT / "apple/Eagl.mm", ROOT / "tests/eagl_scene.mm", "-o", cls.exe], check=True)

    def exercise(self, mode, **options):
        env = {k: v for k, v in os.environ.items() if not k.startswith("RISING_SUN_")}
        result = subprocess.run([self.exe, mode], env=dict(env, **options))
        if result.returncode == 77:
            self.skipTest(f"No compatible Metal device for {mode}")
        result.check_returncode()

    def test_ammo_icons_match_reference_margins_across_aspects(self):
        self.exercise("ammo-icons")

    def test_ammo_digits_and_weapon_name_match_reference_across_aspects(self):
        self.exercise("ammo-text")

    def test_perspective_and_orthographic_pixel_center_on_both_axes(self):
        self.exercise("pixel-centers")

    def test_additive_particle_stays_bright_across_the_msaa_diagonal(self):
        self.exercise("spark")

    def test_transient_geometry_offsets_spill_fallback_and_slot_retirement(self):
        self.exercise("streamed-geometry")

    def test_additive_partial_coverage_inside_the_pixel_center(self):
        self.exercise("additive-edges")

    def test_sprite_sampling_preserves_the_shared_diagonal_and_partial_outer_edges(self):
        self.exercise("sprite-sampling")

    def test_msaa_edges_sample_inside_mesh_and_particle_triangles(self):
        self.exercise("covered-texels")

    def test_mip_selection_at_partially_covered_edges_preserves_bias(self):
        self.exercise("mip-edges")

    def test_reused_mesh_constant_sampler_and_texture_rebinding(self):
        self.exercise("resource-bindings")

    def test_multiple_depth_clears_preserve_color_and_msaa_edges(self):
        self.exercise("depth-clears")

    def test_particle_replay_frame_ownership_alpha_blending_depth_and_msaa(self):
        self.exercise("particle-replay")

    def test_filtered_particle_channels_match_general_material_across_subtexels(self):
        self.exercise("filtered-channels")

    def test_channel_and_fog_rounding_at_every_half_step(self):
        self.exercise("rounding")

    def test_particle_signed_uv_wrap_quantization_filtering_and_transparent_texels(self):
        self.exercise("particle-coordinates")

    def test_true_color_history_sampling_at_full_and_half_size_on_both_axes(self):
        self.exercise("history-sampling")

    def test_framebuffer_blur_history_msaa_ready_resize_disable_and_target_replacement(self):
        self.exercise("history")

    def test_isolation_requires_explicit_verify_unchanged_strip_lists_and_fresh_poses(self):
        for mode in ("verify", "off", "native"):
            self.exercise("isolate", RISING_SUN_EAGL=mode)

    def test_state_writes_wait_for_reference_fifo_and_cancel_on_rewind(self):
        self.exercise("deferred-save")

    def test_vi_uses_exact_live_frame_and_rejects_stale_or_modified_images(self):
        self.exercise("video-selection")

    def test_scanout_excludes_partial_aliases_pending_writes_and_mixed_formats(self):
        self.exercise("scanout-ranges")

    def test_fifo_owner_across_breakpoints_invalid_scanout_and_reset(self):
        self.exercise("fifo")

    def test_direct_mesh_reuse_has_no_pending_reference_draw(self):
        self.exercise("direct-geometry")

    def test_world_point_light_slots_attenuation_and_metal_result(self):
        self.exercise("world-lighting")

    def test_soldiers_keep_one_palette_when_submission_order_or_visibility_changes(self):
        self.exercise("moving-actors")

    def test_vehicle_strips_share_the_instance_transform_and_teleport_guard(self):
        self.exercise("moving-vehicles")

    def test_billboard_identity_survives_particle_expiry_and_emitter_motion(self):
        self.exercise("moving-particles")

    def test_tracers_only_follow_unique_forward_paths(self):
        self.exercise("moving-tracers")

    def test_effect_streams_render_separate_and_paired_views_without_changing_final_pixels(self):
        self.exercise("effect-views")

    def test_shared_skin_palette_reordered_actors_and_joint_discontinuity(self):
        self.exercise("actor-owner")

    def test_bounded_skin_and_equipment_interpolate_as_one_actor(self):
        self.exercise("bounded-skin")

    def test_frozen_skin_survives_unlink_until_stream_eviction(self):
        self.exercise("bodies", RISING_SUN_PERSISTENT_BODIES="1")

    def test_synthetic_overdraw_and_adaptive_recovery(self):
        options = {"RISING_SUN_STRESS_4X": "1"} if os.getenv("RISING_SUN_STRESS_4X") == "1" else {}
        self.exercise("stress", **options)

    def test_actor_slots_lens_orthographic_discontinuities_and_gpu_budget(self):
        self.exercise("view-history")

    def test_fresh_look_world_pixels_consumption_midpoint_and_guards(self):
        self.exercise("fresh-look", RISING_SUN_EAGL="direct")

    def test_60_90_120_hz_native_views_and_unchanged_final_resolve(self):
        self.exercise("native-views")

    def test_adaptive_both_poses_resolve_at_selected_size_and_keep_msaa(self):
        self.exercise("fitted-views")

    def test_paired_msaa_preserves_independent_occlusion_alpha_and_depth(self):
        self.exercise("paired-views")

    def test_gpu_timing_requires_offscreen_and_preserves_resolves(self):
        env = {k: v for k, v in os.environ.items() if not k.startswith("RISING_SUN_")}
        env["RISING_SUN_EAGL_PROFILE_PAIRS"] = "1"
        for offscreen in (False, True):
            if offscreen:
                env["RISING_SUN_OFFSCREEN"] = "1"
            result = subprocess.run([self.exe, "native-views"], env=env,
                                    stderr=subprocess.PIPE, text=True)
            if result.returncode == 77:
                self.skipTest("No Metal device")
            self.assertEqual(result.returncode, 0, result.stderr)
            rows = verify.counters(result.stderr, "eagl-profile")
            if not offscreen:
                self.assertFalse(rows)
                continue
            self.assertEqual([r["views"] for r in rows if r["views"]],
                             [1, 1, 1, 2, 2, 2, 3, 3, 3])
            self.assertTrue(all(r["gpu_us"] > 0 for r in rows))

    def test_exchanged_metal_outputs_keep_locked_image_across_wraps_and_teardown(self):
        self.exercise("transfer")

    def test_pause_transition_publishes_delayed_copies_and_their_views_in_order(self):
        self.exercise("delayed-copies")

    def test_scroll_history_rejects_stops_wraps_cuts_swaps_and_hud(self):
        self.exercise("scroll-history")

    def test_scrolling_texture_midpoint_matches_separate_pass_with_static_camera(self):
        self.exercise("scroll-pixels")

    def test_recycled_metal_outputs_wait_for_last_reader_and_preserve_msaa_pixels(self):
        self.exercise("recycle")

    def test_continuous_private_targets_frame_boundaries_and_restore(self):
        self.exercise("stream")

    def test_generated_environment_uvs_and_rigid_camera_light(self):
        self.exercise("environment-fade")

    def test_color_strips_origin_and_cached_lighting(self):
        self.exercise("colors")

    def test_live_sprites_world_compass_panel_and_flash(self):
        self.exercise("sprites")

    def test_fogged_particles_keep_diagonal_and_obey_alpha_test(self):
        self.exercise("fog-particles")

    def test_pre_gx_particle_corners_rounding_tint_uvs_and_bad_inputs(self):
        self.exercise("particle-inputs")

    def test_particle_store_sites_and_every_byte_across_wrapped_gather_lines(self):
        self.exercise("particle-packets")

    def test_particle_geometry_array_and_mixed_indices(self):
        self.exercise("particle-geometry")

    def test_positioned_glyphs_palette_and_unscaled_tint(self):
        self.exercise("glyphs")

    def test_opt_in_and_reference_switches(self):
        self.exercise("off")
        self.exercise("off", RISING_SUN_EAGL="bogus")
        self.exercise("native", RISING_SUN_EAGL="native")
        self.exercise("verify", RISING_SUN_EAGL="verify")
        self.exercise("off", RISING_SUN_EAGL="native", RISING_SUN_NO_NATIVE_RENDERER="1")
        self.exercise("off", RISING_SUN_EAGL="verify", RISING_SUN_NO_NATIVE_GEOMETRY="1")

    def test_live_framebuffer_matches_scale_for_every_aspect_and_sample_count(self):
        self.exercise("live-dimensions")

    def test_live_preparation_keeps_reference_until_matching_target_ready(self):
        self.exercise("prepare-live")

    def test_direct_play_uses_boundaries_without_capture_or_profile_settings(self):
        self.exercise("direct", RISING_SUN_EAGL="direct")
        self.exercise("direct", RISING_SUN_EAGL="direct", RISING_SUN_OFFSCREEN="1")
        self.exercise("off", RISING_SUN_EAGL="direct", RISING_SUN_NO_NATIVE_RENDERER="1")

    def test_present_requires_a_visible_native_timing_replay(self):
        opts = dict(RISING_SUN_EAGL_STREAM="present", RISING_SUN_CAPTURE_UPDATE="123")
        self.exercise("present", RISING_SUN_EAGL="native", **opts)
        self.exercise("native", RISING_SUN_EAGL="native", RISING_SUN_EAGL_STREAM="present")
        self.exercise("native", RISING_SUN_EAGL="native", RISING_SUN_OFFSCREEN="1", **opts)
        self.exercise("verify", RISING_SUN_EAGL="verify", **opts)
        self.exercise("off", **opts)

    def test_world_mesh_attributes_strip_boundaries_and_cycles(self):
        self.exercise("convert")

    def test_reject_bad_addresses_arrays_commands_and_lengths(self):
        self.exercise("reject")

    def test_byte_budget_evicts_and_resets(self):
        self.exercise("pressure")

    def test_content_reuse_restore_rewind_and_expiry(self):
        self.exercise("cache")

    def test_mixed_index_widths_and_skip_sentinels(self):
        self.exercise("mixed")

    def test_multiple_instances_and_queue_overflow(self):
        self.exercise("instances")

    def test_field_boundary_retains_unconsumed_instances_and_expires_stale_poses(self):
        self.exercise("field")

    def test_static_material_dispatch_and_missing_reference_list_detection(self):
        for mode in ("off", "verify", "native"):
            self.exercise("static-materials", RISING_SUN_EAGL=mode)

    def test_native_transforms_camera_and_material_guards(self):
        self.exercise("materials")

    def test_mips_palettes_and_tile_formats(self):
        self.exercise("textures")

    def test_particle_observer_keeps_pending_interrupt_but_rejects_faulted_stores(self):
        self.exercise("particle-interrupt")

    def test_particle_batches_winding_additive_blending_and_per_emitter_fog(self):
        self.exercise("quad")

    def test_actor_bone_weights_matrix_selection_and_lighting(self):
        self.exercise("actors")

    def test_metal_depth_clear_msaa_palette_reuse_and_alpha(self):
        self.exercise("surface")

    def test_direct_metal_draw_after_source_release(self):
        self.exercise("metal")


class ReplayTests(unittest.TestCase):
    def test_direct_boot_requires_takeover_without_missed_draws(self):
        log = "[eagl-live] begin=1 update=6 checked=2 width=1920 height=1344 samples=1"
        frame = ("[eagl-play] update=8 submitted=1 registered=1 draws=3 views=0 moving=0 bridged=0 errors=0 "
                 "history=0 requests=0 copies=0 blends=0")
        good = log + "\n" + frame
        verify.perf.smoke.check_live_boot(good, 3)
        miss = "[eagl-live] begin=0 update=81 direct=1 frames=74 registered=74 errors=1 saves=0"
        for bad in ("", log, frame, good.replace("checked=2", "checked=0"),
                    good.replace("width=1920", "width=1792"), good.replace("height=1344", "height=1440"),
                    good + "\n" + miss + "\n" + good, good.replace("bridged=0", "bridged=1"),
                    good.replace("registered=1", "registered=0"), good + "\n" + frame):
            with self.assertRaises(ValueError):
                verify.perf.smoke.check_live_boot(bad, 3)

    def test_packaged_layout_requires_all_modes_and_every_extra_view(self):
        def evidence(mode, samples, index):
            w, h = [(960, 720), (1152, 720), (1280, 720), (1280, 549)][mode]
            return (f"[eagl-layout] update={index} mode={mode} samples={samples} timed=1 compared=1 equal=1 "
                    f"x={(1281-w)//2} y={(721-h)//2} w={w} h={h} width=1280 height=720 views=1\n"
                    f"[eagl-pixels] update={index} view=0 width=1280 height=720 changed=0\n"
                    f"[eagl-pixels] update={index} view=1 width=1280 height=720 changed=0\n")

        check = verify.perf.smoke.check_layout_changes
        boot = evidence(0, 1, 9)
        self.assertEqual(check(boot, False), 2)
        log = "".join(evidence(mode, samples, t) for t, (mode, samples) in
                      enumerate(((1, 2), (2, 2), (3, 2), (2, 4)), 1))
        self.assertEqual(check(log, True), 8)
        for bad in (boot, log + log.splitlines()[-1], log.splitlines()[0],
                    log.replace("samples=4", "samples=2"), log.replace("mode=3", "mode=2"),
                    log.replace("view=1", "view=0"), log.replace("height=720 changed", "height=721 changed"),
                    log.replace("views=1", "views=0"), log.replace("equal=1", "equal=0"),
                    log.replace("timed=1", "timed=0"), log.replace("y=86", "y=85"),
                    log.replace("x=64", "x=-1"), log.replace("changed=0", "changed=1"),
                    log.replace("width=1280", "width=0"), log.replace("w=1152", "w=0")):
            with self.assertRaises(ValueError):
                check(bad, True)

    def test_settings_save_requires_retirement_and_release_in_order(self):
        log = """[eagl-live] begin=1 update=50
[eagl-defer] slot=0 tick=100
[eagl-live] begin=0 update=102 direct=1 frames=50 registered=50 errors=0 saves=1
[eagl-resume-save] slot=0 tick=103 accepted=1
[eagl-live] begin=1 update=110
[eagl-defer] slot=1 tick=120
[eagl-live] begin=0 update=121 direct=1 frames=10 registered=10 errors=0 saves=2
[eagl-resume-save] slot=1 tick=122 accepted=1"""
        verify.perf.smoke.check_live_saves(log)
        for bad in (log.rsplit("\n", 1)[0], log.replace("saves=2", "saves=0"),
                    log.replace("registered=10", "registered=9"), log.replace("errors=0", "errors=1"),
                    log.replace("accepted=1", "accepted=0"), log.replace("tick=122", "tick=119")):
            with self.assertRaises(ValueError):
                verify.perf.smoke.check_live_saves(bad)

    def test_composition_gaps_exclude_warmup_and_cannot_be_hidden_by_surplus_views(self):
        rows = [dict(update=i, views=n) for i, n in enumerate((1, 0, 0, 3, 0, 0, 2, 0, 0, 0))]
        self.assertEqual(verify.view_coverage(rows, 1, 7), dict(
            updates=6, paired=2, longest_without_extra=dict(first=1, last=2, updates=2)))
        self.assertEqual(verify.view_coverage(rows, 1, 10)["longest_without_extra"],
                         dict(first=7, last=9, updates=3))
        self.assertIsNone(verify.view_coverage(rows, 3, 4)["longest_without_extra"])
        self.assertEqual(verify.view_coverage(rows, 7, 10)["paired"], 0)

    def test_vi_allows_initial_allocations_but_detects_a_broken_recycler(self):
        log = "".join(f"[eagl-frame] update={i} id={i} recycled={int(i >= 2)} serial={i+1} target=0 fb=0\n"
                      f"[eagl-vi] update={i} source={i} native=1 id={i} width=640 height=448 stride=1280 serial={i+1}\n"
                      f"[eagl-compose] update={i} source={i} serial={i+1}\n" for i in range(20))
        self.assertEqual(verify.scanout_sample(log, 0, 20), 18)
        with self.assertRaises(ValueError):
            verify.scanout_sample(log.replace("recycled=1", "recycled=0", 1), 0, 20)

    def test_native_scanout_requires_same_metal_image_without_reference_framebuffer(self):
        def events(tick, serial):
            return (f"[eagl-frame] update={tick} id={tick} recycled=1 serial={serial} target=0 fb=0\n"
                    f"[eagl-vi] update={tick} source={tick} native=1 id={tick} width=640 height=448 "
                    f"stride=1280 serial={serial}\n"
                    f"[eagl-compose] update={tick} source={tick} serial={serial}\n")
        log = events(1, 8) + events(2, 10)
        self.assertEqual(verify.scanout_sample(log, 1, 3), 2)
        for bad in (log.replace("target=0", "target=1"), log.replace("fb=0", "fb=1"),
                    log.replace("fb=0", ""), log.replace("serial=8", "serial=0"),
                    log.replace("serial=10", "serial=8"), log.replace("serial=10", "serial=7"),
                    log.replace("1280 serial=8", "1280 serial=10"),
                    log.replace("source=1 serial=8", "source=1 serial=9")):
            with self.assertRaisesRegex(ValueError, "Metal publication"):
                verify.scanout_sample(bad, 1, 3)

    def test_screen_requires_exact_views_and_final_pixels_including_camera_cuts(self):
        log = """[eagl-play] update=1 views=10
[eagl-play] update=2 views=11
[eagl-play] update=3 views=11
[eagl-frame] update=2 id=50 recycled=0 serial=71 target=0 fb=0
[eagl-frame] update=3 id=51 recycled=1 serial=72 target=0 fb=0
[eagl-vi] update=3 source=2 native=1 id=50 width=640 height=448 stride=1280 serial=71
[eagl-compose] update=3 source=2 views=1 ui=24 checked=1 width=80 height=45 serial=71
[eagl-layout] update=3 mode=2 samples=2 timed=1 compared=1 equal=1 x=0 y=0 w=80 h=45 width=80 height=45 views=1
[eagl-submit] update=3 views=1
[eagl-vi] update=3 source=2 native=1 id=50 width=640 height=448 stride=1280 serial=71
[eagl-vi] update=4 source=3 native=1 id=51 width=640 height=448 stride=1280 serial=72
[eagl-compose] update=4 source=3 views=0 ui=0 checked=1 width=90 height=40 serial=72
[eagl-layout] update=4 mode=2 samples=2 timed=1 compared=1 equal=1 x=10 y=0 w=71 h=40 width=90 height=40 views=0
[eagl-submit] update=4 views=0
[eagl-pixels] update=4 view=0 width=90 height=40 changed=0
[eagl-pixels] update=3 view=0 width=80 height=45 changed=0
[eagl-pixels] update=3 view=1 width=80 height=45 changed=0"""
        stream = dict(end=4, completed=2)
        coverage = dict(updates=1, paired=0, longest_without_extra=dict(first=4, last=4, updates=1))
        self.assertEqual(verify.screen_sample(log, stream, [3, 4]),
                         dict(real=2, extra=1, recycled=1, native_only=0, ui_frames=1, compared_ui=2,
                              coverage=coverage,
                              checked=3, pixels=10800))
        solo = log.split("\n[eagl-pixels]")[0].replace("checked=1", "checked=0")
        solo = solo.replace("compared=1 equal=1", "compared=0 equal=0")
        self.assertEqual(verify.screen_sample(solo, stream),
                         dict(real=2, extra=1, recycled=1, native_only=2, ui_frames=1, compared_ui=0,
                              coverage=coverage,
                              checked=0, pixels=0))
        with self.assertRaises(ValueError):
            verify.screen_sample(solo.replace("checked=0", "checked=1"), stream)
        for bad in (log.replace("source=3", "source=2"), log.replace("source=2", "source=0"),
                    log.replace("views=11", "views=10"), log.replace("width=90", "width=0"),
                    log.replace("width=80", "width=70", 1), log.replace("view=1", "view=0"),
                    log.replace("changed=0", "changed=1"), log.replace("update=4", "update=3"),
                    log.replace("eagl-vi", "other"), log.replace("eagl-frame", "other"),
                    log.replace("native=1", "native=0", 1), log.replace("stride=1280", "stride=640"),
                    log.replace("id=51", "id=50"), log.replace("id=51", "id=52", 1),
                    log.replace("recycled=0", "recycled=2"), log.replace("width=640", "width=639"),
                    log.replace("eagl-layout", "other"), log.replace("eagl-layout", "other", 1),
                    log.replace("mode=2", "mode=1"), log.replace("samples=2", "samples=4"),
                    log.replace("compared=1 equal=1", "compared=0 equal=0"),
                    log.replace("timed=1", "timed=0"), log.replace("equal=1", "equal=0"),
                    log.replace("x=10", "x=9"), log.replace("w=71", "w=80"),
                    log.replace("eagl-submit", "other"), log.replace("ui=24", "ui=23"),
                    log.replace("checked=1", "checked=0"), log.replace("ui=", "other="),
                    log.replace("[eagl-submit] update=3 views=1", "[eagl-submit] update=3 views=0"),
                    log.replace("\n[eagl-submit] update=4 views=0", "") + "\n[eagl-submit] update=3 views=1",
                    log + "\n[eagl-submit] update=4 views=0",
                    log.replace("eagl-compose", "eagl-screen"), log.rsplit("\n", 1)[0],
                    log + "\n" + log.splitlines()[-1]):
            with self.assertRaises(ValueError):
                verify.screen_sample(bad, stream, [3, 4])
        with self.assertRaises(ValueError):
            verify.screen_sample(log, stream, [3, 4, 5])

    def test_opening_history_reseeds_after_disable_or_target_change(self):
        event = "[eagl-live] begin=1 update=6 checked=2 width=1920 height=1344 samples=1"
        frames = [(4096, 1, 1), (0, 1, 1), (4096, 2, 1), (4096, 3, 2), (8192, 4, 2)]
        rows = [f"[eagl-play] update={t+7} submitted={t} registered={t} bridged=0 errors=0 "
                f"history={addr} requests={n} copies={n} blends={b}"
                for t, (addr, n, b) in enumerate(frames, 1)]
        log = "\n".join([event, *rows])
        verify.perf.smoke.check_live_boot(log, 3)
        for bad in (log.replace("copies=2 blends=1", "copies=2 blends=2"),
                    log.replace("copies=4 blends=2", "copies=4 blends=3"),
                    log.replace("requests=2", "requests=1"), log.replace("copies=3", "copies=2"),
                    log.replace("history=0", "history=4096"), log.replace("blends=1", "")):
            with self.assertRaises(ValueError):
                verify.perf.smoke.check_live_boot(bad, 3)

    def test_framebuffer_copies_belong_to_the_following_display(self):
        case = dict(start=2196, end=2197, name="deck-combat")
        monitor = "[eagl-mmu] enabled=1"
        copy = "[eagl-copy] ram=0 vram=1 depth=0 access=0 width=640 height=448 "
        xfb = copy + "xfb=1 fmt=15 half=0 stride=1280 addr=4096 update="
        tex = copy + "xfb=0 fmt=4 half=1 stride=2560 addr=1048576 update=2195"
        control = "\n".join([monitor, xfb + "2195", tex, xfb + "2196", xfb + "2197"])
        rows = [f"[eagl-play] update={tick} xfb=4096 requests={n} copies={n} blends={n} history={addr}"
                for tick, n, addr in ((2195, 2, 1048576), (2196, 3, 1048576), (2197, 3, 0))]
        log = "\n".join([monitor, *rows])
        expected = dict(displays=2, history=1, blends=1)
        self.assertEqual(verify.framebuffer_sample(control, log, case), expected)
        same_tick = control.replace(tex, tex.replace("2195", "2196"))
        self.assertEqual(verify.framebuffer_sample(same_tick, log, case), expected)
        # Simulate the start of a new effect instead of a warmed deck frame.
        fresh = log.replace("history=1048576", "history=0", 1).replace("blends=3", "blends=2")
        self.assertEqual(verify.framebuffer_sample(control, fresh, dict(case, name="custom")),
                         dict(expected, blends=0))
        with self.assertRaises(ValueError):
            verify.framebuffer_sample(control, fresh, case)
        with self.assertRaises(ValueError):
            verify.framebuffer_sample(control, log.replace("history=1048576", "history=0", 1),
                                      dict(case, name="custom"))
        for bad in (control.replace(monitor, ""), control.replace(tex, ""),
                    control.replace(tex, tex + "\n" + tex), control.replace(xfb + "2195", ""),
                    control.replace(xfb + "2197", ""), control.replace("fmt=4", "fmt=5"),
                    control.replace("depth=0", "depth=1"), control.replace("vram=1", "vram=0"),
                    control.replace("ram=0", "ram=1"), control.replace("access=0", "access=1"),
                    control.replace("stride=2560", "stride=1280"), control.replace("half=1", "half=0"),
                    control.replace("width=640", "width=320"), control.replace("4096", "4097"),
                    control.replace("1048576", "25165792"), control.replace("1048576", "2097152"),
                    control + "\n[eagl-access] update=2195 write=0 addr=32"):
            with self.assertRaises(ValueError):
                verify.framebuffer_sample(bad, log, case)
        for bad in (log.replace(monitor, ""), log.replace(rows[0], ""), log.replace("xfb=4096", "xfb=8192"),
                    log.replace("requests=3", "requests=2"), log.replace("copies=3", "copies=4"),
                    log.replace("blends=3", "blends=2"), log.replace("history=0", "history=1048576"),
                    log.replace("history=", "missing="), log + "\n" + tex,
                    log + "\n[eagl-access] update=2197 write=1 addr=32"):
            with self.assertRaises(ValueError):
                verify.framebuffer_sample(control, bad, case)
        # Losing both sides of the history trace cannot pass this checkpoint.
        with self.assertRaisesRegex(ValueError, "deck history"):
            verify.framebuffer_sample(control.replace(tex, ""),
                                      log.replace("=3 ", "=2 ").replace("history=1048576", "history=0"), case)

    def test_motion_modes_verify_the_worker_and_view_counts(self):
        stream = dict(end=7, completed=2)
        single = "[eagl-compose] update=6 views=0\n[eagl-compose] update=7 views=0"
        worker = "\n[eagl-dispatch] update=6\n[eagl-dispatch] update=7"
        smooth = single.replace("views=0", "views=1", 1) + worker
        verify.check_motion(single, stream, "off")
        verify.check_motion(single + worker, stream, "independent")
        verify.check_motion(smooth, stream, "smooth")
        for log, mode in ((single + worker, "off"), (single, "independent"),
                          (single + worker, "smooth"), (smooth, "independent"),
                          (smooth.replace("views=1", "views=2"), "smooth"),
                          (smooth + worker, "smooth")):
            with self.assertRaises(ValueError):
                verify.check_motion(log, stream, mode)

    def test_live_play_needs_contiguous_native_registration_and_no_bridge(self):
        event = "[eagl-live] begin=1 update=1 checked=2 width=1920 height=1344 samples=2"
        rows = [f"[eagl-play] update={t} submitted={t} registered={t} draws={t*2} "
                f"views={t} moving={t*3} bursts={10*t} batched={8*t} bridged=0 errors=0" for t in range(2, 7)]
        log = "\n".join([event, *rows])
        case = dict(start=4, end=6)
        self.assertEqual(verify.play_sample(log, case),
                         dict(first=1, end=6, completed=4, registered=4, draws=8, views=4, moving=12,
                              bursts=40, batched=32))
        for bad in (log + "\n" + event, log.replace("checked=2", "checked=0"),
                    log.replace("width=1920", "width=2389"), log.replace("height=1344", "height=1080"),
                    log.replace("samples=2", "samples=1"), log.replace(rows[2], ""),
                    log.replace("registered=4", "registered=3"), log.replace("draws=8", "draws=6"),
                    log.replace("views=4", "views=2"), log.replace("moving=12", "moving=9"),
                    log.replace("bursts=40", ""), log.replace("batched=32", "batched=23"),
                    log.replace("batched=32", "batched=34"),
                    "\n".join([event, *(row.replace(f"batched={8*t}", "batched=0")
                                        for t, row in enumerate(rows, 2))]),
                    log.replace("bridged=0", "bridged=1"),
                    log.replace("errors=0", "errors=1")):
            with self.assertRaises(ValueError):
                verify.play_sample(bad, case)

    def test_play_requires_independent_particle_bytes_on_every_captured_run(self):
        event = "[eagl-live] begin=1 update=1 checked=2 width=1920 height=1344 samples=2"
        rows = [f"[eagl-play] update={t} submitted={t} registered={t} draws={t*2} "
                f"views=0 moving=0 bursts={10*t} batched={8*t} bridged=0 errors=0 packets={t} quads={t} packet_errors=0"
                for t in range(2, 7)]
        stores = [f"[eagl-store] pc={0x80060eb0 + i*4} width={1 if i < 16 else 4}" for i in range(36)]
        log = "\n".join([event, *rows, *stores, stores[0]])
        case = dict(name="pearl-slot2", start=4, end=6)
        result = verify.play_sample(log, case, packets=True)
        self.assertEqual((result["packets"], result["store_sites"]), (4, 36))
        for bad in (log.replace(stores[0], ""), log.replace("width=1\n", "width=4\n"),
                    log.replace(str(0x80060eb0), str(0x80060eb1))):
            with self.assertRaises(ValueError):
                verify.play_sample(bad, case, packets=True)
        for bad in (log.replace("packets=4", "packets=3"), log.replace("quads=5", ""),
                    log.replace("packet_errors=0", "packet_errors=1"),
                    log.replace("packets=5 quads=5", "packets=1 quads=1"),
                    log.replace("packet_errors=0", "")):
            with self.assertRaises(ValueError):
                verify.play_sample(bad, case, packets=True)
        empty = log
        for t in range(2, 7):
            empty = empty.replace(f"packets={t} quads={t}", "packets=0 quads=0")
        with self.assertRaises(ValueError):
            verify.play_sample(empty, case, packets=True)
        case["name"] = "kwai"
        self.assertEqual(verify.play_sample(empty, case, packets=True)["packets"], 0)

    def test_pair_profile_separates_warmup_and_unpaired_gpu_work(self):
        log = """[eagl-profile] tick=12 views=0 gpu_us=7000
[eagl-profile] tick=13 views=1 gpu_us=30000
[eagl-profile] tick=14 views=0 gpu_us=8000
[eagl-profile] tick=15 views=1 gpu_us=32000"""
        stream = dict(first=12, end=16, completed=4, timed=4, views=2,
                      total_us=77000, peak_us=32000)
        self.assertEqual(verify.pair_profile(log, stream),
                         dict(pairs=2, unpaired=1, warmup_us=7000, mean_us=31000,
                              p95_us=32000, peak_us=32000, above_30ms=1))
        for bad in ("", log + "\n" + log, log.replace("tick=13", "tick=12"),
                    log.replace("gpu_us=7000", "gpu_us=0"), log.replace("32000", "31000"),
                    log.replace("views=1", "views=2"), log.replace("views=1", "views=0"),
                    log.replace("views=0", "views=1"), log.replace("gpu_us=", "bad=")):
            with self.assertRaises(ValueError):
                verify.pair_profile(bad, stream)
        for key in ("timed", "completed", "views", "total_us", "peak_us", "end"):
            with self.assertRaises(ValueError):
                verify.pair_profile(log, dict(stream, **{key: 0}))

    def test_boat_pair_profile_requires_sharing_every_update_after_warmup(self):
        log = """[eagl-profile] tick=12 views=0 gpu_us=7000
[eagl-profile] tick=13 views=1 gpu_us=30000
[eagl-profile] tick=14 views=1 gpu_us=8000"""
        stream = dict(first=12, end=15, completed=3, timed=3, views=2,
                      total_us=45000, peak_us=30000)
        for row in (stream, dict(stream, paired=0), dict(stream, paired=1)):
            with self.assertRaises(ValueError):
                verify.pair_profile(log, row, "pearl-slot2")
        result = verify.pair_profile(log, dict(stream, paired=2), "pearl-slot2")
        self.assertEqual(result["pairs"], 2)
        with self.assertRaises(ValueError):
            verify.pair_profile(log.replace("views=1", "views=0", 1),
                                dict(stream, views=1, paired=1), "pearl-slot2")

    def test_disposable_save_must_land_inside_the_right_stream(self):
        stream = dict(first=10, end=25)
        log = """[eagl-fifo] begin=1 update=10
[eagl-save] direct=1 tick=16 after=17 accepted=1
[eagl-defer] slot=1 tick=16
[eagl-fifo] begin=0 update=24
[eagl-resume-save] slot=1 tick=26 accepted=1"""
        with tempfile.TemporaryDirectory() as base:
            root = Path(base)
            slot = root / "StateSaves" / "GR8E69-slot-1.sav"
            slot.parent.mkdir()
            with self.assertRaises(ValueError):
                verify.saved_checkpoint(root, log, stream, True)
            slot.write_bytes(b"GR8E69" + bytes(6) + b"RSD1" + bytes(1024))
            self.assertEqual(verify.saved_checkpoint(root, log, stream, True)[0], slot)
            control = log.splitlines()[1].replace("direct=1", "direct=0")
            self.assertEqual(verify.saved_checkpoint(root, control, stream, False)[0], slot)
            for bad in ("", control, log.replace("accepted=1", "accepted=0"),
                        log.replace("tick=26", "tick=24"), log.replace("eagl-defer", "missed"),
                        log.replace("slot=1", "slot=2"), log.replace("eagl-resume-save", "missed"),
                        log.replace("after=17", "after=24"), log.replace("tick=16", "tick=10"),
                        log.replace("after=17", "after=15"), log + "\n" + log):
                with self.assertRaises(ValueError):
                    verify.saved_checkpoint(root, bad, stream, True)
            slot.write_bytes(b"GR8E69" + bytes(6) + b"RSD2" + bytes(1024))
            with self.assertRaises(ValueError):
                verify.saved_checkpoint(root, log, stream, True)

    def test_restore_requires_success_real_rewind_reference_mode_and_all_updates(self):
        log = """[galaxypad-checkpoint] released_undo_bytes=1000
[scenario] update=18
[scenario] update=19
[scenario] update=20"""
        saved = dict(tick=17, after=17)
        window = dict(start=19, end=20)
        self.assertEqual(verify.restored_trace(log, saved, window), [{"update": 19}, {"update": 20}])
        with self.assertRaises(ValueError):
            verify.restored_trace(log, dict(saved, written=19), window)
        for bad in ("", log + "\nFIFO: Unknown Opcode 0x11", log.replace("update=18", "update=12"), log.replace("update=18", "update=20"),
                    log.replace("update=19", "update=18"), log.replace("released_undo", "unknown"),
                    log + "\n[eagl-fifo] begin=1", log + "\n[eagl] submitted=1"):
            with self.assertRaises(ValueError):
                verify.restored_trace(bad, saved, window)
        sample = dict(update=20, map=1, level=1, fov=100, shots=1, ammo=2, pad=7, timer=123)
        restored = dict(sample, pad=0)
        verify.compare_game([sample], [restored], same_process_history=False)
        with self.assertRaises(ValueError):
            verify.compare_game([sample], [restored])
        with self.assertRaises(ValueError):
            verify.compare_game([sample], [dict(restored, ammo=1)], same_process_history=False)

    def test_require_in_window_mesh_work_and_verification(self):
        log = """[capture] synchronous pipelines
[eagl-confirmed] update=209 vertices=54 strips=7 pixels=710
[eagl] update=210 submitted=10 verified=10 mismatches=0
[eagl] update=270 submitted=20 verified=20 mismatches=0"""
        case = dict(start=200, end=340)
        self.assertEqual(verify.samples(log, "verify", case)["verified"], 20)
        self.assertEqual(verify.samples("[capture] synchronous pipelines", "off", case), {})
        for broken in ("", log.replace("synchronous pipelines", "async"), log.replace("pixels=710", "pixels=0"),
                       log.replace("verified=20", "verified=19"),
                       log.replace("mismatches=0", "mismatches=1", 1), log.replace("270", "370")):
            with self.assertRaises(ValueError):
                verify.samples(broken, "verify", case)
        with self.assertRaises(ValueError):
            verify.samples(log, "off", case)

    def test_draw_state_cannot_silently_fall_back_to_reference(self):
        stats = dict(update=101, submitted=5)
        row = dict(update=101, transforms=5, projection=5, textures=5, material=5)

        def log(values):
            return "[eagl-draw] " + " ".join(f"{k}={v}" for k, v in values.items())

        self.assertEqual(verify.draw_sample(log(row), stats), row)
        for key in row:
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify.draw_sample(log(dict(row, **{key: row[key] - 1})), stats)
        with self.assertRaises(ValueError):
            verify.draw_sample("", stats)

    def test_world_capture_requires_real_texture_and_mesh_work(self):
        line = ("[eagl-scene] update={} draws=10 skipped=0 triangles=12 meshes=4 reused=6 "
                "uploads=2 hits=5 levels=5 differences=0 actors=3 actor_misses=0 particle_misses=0 "
                "unclaimed=0 static_draws=2 replay_draws=10 changed_rgb=0 fast_quads=2 colors=3 arrays=3 hud=3 glyphs=6 immediate_misses=0 mesh_misses=0 quads=2 width=16 height=9 samples=2 saved=1")
        ticks = [20, 80, 140]
        log = "\n".join(line.format(t) for t in ticks)
        self.assertEqual(verify.scene_samples(log, ticks)[80]["levels"], 5)
        for name, fields in (("pearl-slot2", ("colors", "arrays", "hud", "fast_quads", "static_draws")),
                             ("deck-combat", ("glyphs",))):
            verify.scene_samples(log, ticks, name)
            for field in fields:
                value = verify.scene_samples(log, ticks)[80][field]
                with self.subTest(field=field), self.assertRaises(ValueError):
                    verify.scene_samples(log.replace(f"{field}={value}", f"{field}=0", 1), ticks, name)
        for key, value in (("unclaimed=0", "unclaimed=1"), ("static_draws=2", "static_draws=11"),
                           ("immediate_misses=0", "immediate_misses=1"),
                           ("replay_draws=10", "replay_draws=9"), ("changed_rgb=0", "changed_rgb=1"),
                           ("fast_quads=2", "fast_quads=3"), ("mesh_misses=0", "mesh_misses=1"), ("hud=3", "hud=0"), ("hud=3", "hud=11"),
                           ("arrays=3", "arrays=6"), ("hits=5", "hits=4"),
                           ("differences=0", "differences=1"), ("saved=1", "saved=0"),
                           ("uploads=2", "uploads=0"), ("skipped=0", "skipped=1"),
                           ("levels=5", "levels=1"), ("samples=2", "samples=1"),
                           ("actor_misses=0", "actor_misses=2"), ("particle_misses=0", "particle_misses=1"),
                           ("meshes=4", "meshes=1"), ("update=80", "update=20")):
            with self.assertRaises(ValueError):
                verify.scene_samples(log.replace(key, value, 1), ticks)
        with self.assertRaises(ValueError):
            verify.scene_samples(line.format(20), ticks)

    def test_continuous_scene_requires_completion_and_private_resource_reuse(self):
        row = dict(first=150, end=240, begun=90, submitted=90, completed=90, failures=0, failed=0,
                   differences=0, skipped=0, mesh_misses=0, actor_misses=0, particle_misses=0,
                   immediate_misses=0, quads=42, fast_quads=41, draws=990, triangles=1500, hits=930, reused=890, timed=90,
                   over_budget=2, peak_us=25000, total_us=460000, width=2389, height=1344, samples=2)

        def log(**fields):
            return "[eagl-stream] " + " ".join(f"{k}={v}" for k, v in dict(row, **fields).items())

        plain = log()
        row.update(paired=0, views=0)
        self.assertEqual(verify.stream_sample(log(), 150, row), row)
        self.assertEqual(verify.stream_sample(log(views=89, paired=89), 150, row)["paired"], 89)
        for invalid in (plain, log(views=3, paired=4), log(views=91, paired=91),
                        log().replace("paired=0", ""), log().replace("views=0", "")):
            with self.assertRaises(ValueError):
                verify.stream_sample(invalid, 150, row)
        with self.assertRaises(ValueError):
            verify.stream_sample(log(views=1, paired=1, samples=1), 150, dict(row, samples=1))
        for field in row.keys() - {"views"}:
            bad = 1 if row[field] == 0 else 0
            if field in ("timed", "over_budget", "peak_us"):
                bad = 999999
            with self.subTest(field=field), self.assertRaises(ValueError):
                verify.stream_sample(log(**{field: bad}), 150, row, "pearl-slot2")
        for invalid in ("", log() + "\n" + log()):
            with self.assertRaises(ValueError):
                verify.stream_sample(invalid, 150, row)

    def test_blur_handoff_needs_actual_overlap_release_and_post_restore_images(self):
        row = dict(first=100, end=210, begun=110, submitted=110, completed=110, failures=0, failed=0,
                   differences=0, skipped=0, mesh_misses=0, actor_misses=0, particle_misses=0,
                   immediate_misses=0, quads=42, fast_quads=41, draws=990, triangles=1500, hits=930,
                   reused=890, timed=0, over_budget=0, peak_us=0, total_us=0, width=2389, height=1344,
                   samples=2, copies=109, blends=108, restore=213, views=0, paired=0)

        def sample(**fields):
            log = "[eagl-stream] " + " ".join(f"{k}={v}" for k, v in dict(row, **fields).items())
            return verify.stream_sample(log, 100, row, history=True)

        self.assertEqual(sample(), row)
        for field, value in (("copies", 110), ("blends", 0), ("restore", 212), ("failures", 1),
                             ("end", 191), ("end", 315), ("copies", 1)):
            with self.subTest(field=field), self.assertRaises(ValueError):
                sample(**{field: value})

    def test_isolation_requires_same_scene_no_reference_geometry_and_exact_resolve(self):
        base = dict(first=130, end=220, completed=90, draws=120, triangles=400, actors=4,
                    hud=10, quads=200, fast_quads=180, copies=12, blends=11, levels=14)
        control = dict(base, isolated=0, lists=0, vertices=0, primitives=0, bridged=8, comparisons=14)
        isolated = dict(base, isolated=1, lists=7, vertices=300, primitives=20, bridged=0, comparisons=0)
        verify.check_isolation(control, isolated, dict(changed=0))
        for field, value in isolated.items():
            with self.subTest(field=field), self.assertRaises(ValueError):
                verify.check_isolation(control, dict(isolated, **{field: int(not value)}), dict(changed=0))
        with self.assertRaises(ValueError):
            verify.check_isolation(dict(control, bridged=0), isolated, dict(changed=0))
        with self.assertRaises(ValueError):
            verify.check_isolation(control, isolated, dict(changed=1))

    def test_no_decoder_bypass_credit_for_partial_outputs(self):
        row = dict(completed=90, lists=0, primitives=0, vertices=0, bridged=0)
        log = ("[eagl-fifo] begin=1 queued=2\n[eagl-fifo] begin=0 queued=2\n"
               "[eagl-output] outputs=90 copies=90 tokens=90 finishes=777 bursts=1900 published=90 registered=90")
        self.assertEqual(verify.check_output(log, row)["published"], 90)
        with self.assertRaises(ValueError):
            verify.check_output(log.split(" registered=")[0], row)
        with self.assertRaises(ValueError):
            verify.check_output(log.replace("registered=90", "registered=89"), row)
        for key in ("copies", "outputs", "tokens", "finishes", "bursts", "published", "registered", "begin"):
            broken = log.replace(f"{key}=", f"{key}=0 ", 1)
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify.check_output(broken, row)
        for key in row:
            with self.subTest(key=key), self.assertRaises(ValueError):
                verify.check_output(log, dict(row, **{key: 1}))

    def test_output_compares_real_game_capture_with_resolve_and_measures_shading(self):
        from PIL import Image
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for name in ("off", "direct"):
                (root / name).mkdir()
            im = Image.new("RGB", (2, 1))
            for tick in (163, 204):
                im.putpixel((0, 0), (40, 40, 40))
                im.save(root / f"off/frame-{tick}.png")
                im.putpixel((0, 0), (20, 20, 20))
                im.save(root / f"direct/output-{tick}.png")
                im.save(root / f"direct/frame-{tick}.png")
            size = dict(width=2, height=1)
            checks = verify.output_frames(root, 10, size)
            self.assertEqual([c["mean_rgb_error"] for c in checks.values()], [10, 10])
            im.putpixel((0, 0), (21, 20, 20))
            im.save(root / "direct/frame-204.png")
            with self.assertRaises(ValueError):
                verify.output_frames(root, 10, size)

    def test_native_baseline_checks_midpoints_resolves_and_replay_identity(self):
        from PIL import Image

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            current = root / "new" / "deck-combat"
            baseline = root / "old"
            runs = (baseline / current.name / "direct", current / "direct")
            im = Image.new("RGB", (2, 1))
            im.putpixel((1, 0), (90, 80, 70))
            for folder in runs:
                folder.mkdir(parents=True)
                for name in ("resolved", "scene-10", "output-162", "output-163", "middle-163"):
                    im.save(folder / f"{name}.png")
            data = dict(isolated=dict(first=140, end=230, completed=90, views=89),
                        presentation={163: {}}, intermediate={163: {}}, world_only={10: {}})
            report = dict(direct=True, views=True, present=False, blur_handoff=False,
                          results={current.name: data})
            def save():
                (baseline / "report.json").write_text(json.dumps(report))
            save()
            frames = verify.compare_native(baseline, current, data)
            self.assertEqual(len(frames), 5)
            self.assertFalse(verify.rgb_failures(frames, True))
            im.putpixel((1, 0), (90, 81, 70))
            im.save(runs[1] / "middle-163.png")
            checks = verify.compare_native(baseline, current, data)
            self.assertEqual(verify.rgb_failures(checks, True), ["middle-163.png"])
            for changed in (dict(intermediate={164: {}}),
                            dict(isolated=dict(data["isolated"], views=88))):
                with self.assertRaises(ValueError):
                    verify.compare_native(baseline, current, dict(data, **changed))
            (runs[0] / "output-162.png").unlink()
            with self.assertRaises(FileNotFoundError):
                verify.compare_native(baseline, current, data)
            data["error"] = "bad reference"
            save()
            with self.assertRaises(ValueError):
                verify.compare_native(baseline, current, data)

    def test_sustained_display_spans_window_and_requires_per_update_pairs(self):
        rows = [f"[shown] update={10+i//2} middle={1-i%2} us={1000000+16667*i}" for i in range(10)]
        case, direct = dict(start=10, end=14), dict(start=9, end_exclusive=15)
        data = verify.sustained_display("\n".join(rows), case, direct)
        self.assertEqual(verify.sustained_failures(data), [])
        rows[4] = rows[4].replace("update=12", "update=13")
        self.assertEqual(verify.sustained_display("\n".join(rows), case, direct)["unpaired"], 1)
        for key, value in (("unpaired", 1), ("missing_real", 1), ("presented_fps", 58),
                           ("dropped", 1), ("gap_max_ms", 33.33)):
            self.assertTrue(verify.sustained_failures(dict(data, **{key: value})))
        for invalid in (dict(direct, start=11), dict(direct, end_exclusive=14)):
            with self.assertRaises(ValueError):
                verify.sustained_display("\n".join(rows), case, invalid)

    def test_longest_run_at_game_cadence_excludes_missing_or_extra_callbacks(self):
        def gap(*ticks):
            log = "\n".join(f"[shown] update={i} middle=1 us={1000000 + j * 5000}"
                            for j, i in enumerate(ticks))
            log += "\n[shown] update=12 middle=1 us=0"
            case, direct = dict(start=10, end=14), dict(start=9, end_exclusive=16)
            return verify.sustained_display(log, case, direct)["longest_unpaired"]
        self.assertIsNone(gap(10, 11, 12, 13, 14))
        self.assertEqual(gap(9, 15), dict(first=10, last=14, updates=5))
        self.assertEqual(gap(12), dict(first=10, last=11, updates=2))
        self.assertEqual(gap(10, 10, 14), dict(first=11, last=13, updates=3))
        self.assertEqual(gap(11), dict(first=12, last=14, updates=3))

    def test_display_gap_separates_missing_composition_from_late_callbacks(self):
        log = """[shown] update=10 middle=0 us=1000
[shown] update=11 middle=0 us=36000
[eagl-screen] update=11 source=11 views=1
[shown] update=11 middle=1 us=2000
[eagl-screen] update=12 source=12 views=1
[shown] update=12 middle=0 us=386000
[shown] update=12 middle=1 us=0
[timing] update=12 wall=351215 cpu=14495
[shown] update=13 middle=0 us=419333
[shown] update=14 middle=0 us=950000"""
        data = verify.display_gaps(log, 11, 14)
        self.assertEqual(data["unpaired"], 2)
        self.assertEqual(data["composed_unshown"], 1)
        self.assertEqual(data["longest_display_gap"],
                         dict(us=350000, previous=11, previous_middle=False,
                              update=12, middle=False, wall_us=351215, cpu_us=14495))
        gap = verify.display_gaps(log, 11, 12)["longest_display_gap"]
        self.assertEqual((gap["us"], gap["previous_middle"], gap["cpu_us"]), (34000, True, None))
        self.assertIsNone(verify.display_gaps(log, 12, 13)["longest_display_gap"])

    def test_offscreen_views_must_differ_from_both_endpoints(self):
        from PIL import Image
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            folder = root / "direct"
            folder.mkdir()
            im = Image.new("RGB", (3, 1))
            for tick in (163, 204):
                for i, label in enumerate((f"output-{tick-1}", f"middle-{tick}", f"output-{tick}")):
                    im.putpixel((0, 0), (i+1, 0, 0))
                    im.save(folder / (label + ".png"))
            row = dict(completed=90, moving=6, views=2)
            checks = verify.intermediate_frames(root, 10, row)
            self.assertEqual(checks[163], dict(from_previous=1, from_current=1))
            for endpoint in (203, 204):
                (folder / "middle-204.png").write_bytes((folder / f"output-{endpoint}.png").read_bytes())
                with self.assertRaises(ValueError):
                    verify.intermediate_frames(root, 10, row)

    def test_display_probe_needs_real_timestamps_for_every_direct_image(self):
        log = ("[shown] update=10 middle=0 us=0\n"
               "[shown] update=11 middle=0 us=1000000\n"
               "[shown] update=12 middle=0 us=1033333\n"
               "[shown] update=13 middle=0 us=1066666\n"
               "[shown] update=14 middle=0 us=0")
        row = dict(first=9, end=13, completed=3)
        self.assertAlmostEqual(verify.display_sample(log, row)["presented_fps"], 30, places=3)
        for bad in (log.replace("1033333", "0"), log.replace("1033333", "1000000"),
                    log.replace("update=12", "update=13"),
                    log.replace("update=11 middle=0", "update=11 middle=1")):
            with self.assertRaises(ValueError):
                verify.display_sample(bad, row)

    def test_bad_drawable_keeps_diagnostics_but_cannot_pass(self):
        log = ("[shown] update=11 middle=0 us=1000000\n"
               "[shown] update=12 middle=0 us=1033333\n"
               "[eagl-screen] update=12 source=11 views=1\n"
               "[shown] update=12 middle=1 us=0\n")
        metrics = dict(speed=1, fps=30, updates=30, rate_min=30, rate_max=30,
                       gaps100=0, gaps50=0, frames=2, underruns=1)
        stream = dict(first=9, end=12, completed=2, views=1, moving=3)
        result = dict(metrics=metrics, stream=stream)
        verify.check_presentation(log, dict(start=12, end=12), result, True)
        self.assertIn("audio underruns", result["error"])
        self.assertIn("presentation timestamps", result["error"])
        self.assertNotIn("display", result)
        self.assertNotIn("sustained", result)
        self.assertEqual(result["unverified_display"]["dropped"], 1)
        self.assertEqual(result["unverified_display"]["composed_unshown"], 1)
        self.assertEqual(result["unverified_display"]["longest_display_gap"]["update"], 12)
        self.assertEqual(result["unverified_display"]["middle"], 0)
        self.assertEqual(result["metrics"]["fps"], 30)

    def test_display_pairs_require_matching_native_sources_and_presentation_order(self):
        log = ("[shown] update=11 middle=0 us=1000000\n"
               "[shown] update=12 middle=0 us=1033333\n"
               "[eagl-screen] update=12 source=11 views=1\n"
               "[shown] update=12 middle=1 us=1016667\n"
               "[shown] update=13 middle=0 us=1066666\n")
        row = dict(first=9, end=13, completed=3, views=2, moving=18)
        result = verify.display_sample(log, row)
        self.assertEqual((result["middle"], result["composed"], result["unshown"]), (1, 1, 1))
        for bad in (log.replace("1016667", "1033334"), log.replace("1016667", "999999"),
                    log.replace("source=11", "source=9"), log.replace("source=11", "source=13"),
                    log.replace("eagl-screen", "other"), log.replace("views=1", "views=3")):
            with self.assertRaises(ValueError):
                verify.display_sample(bad, row)
        with self.assertRaises(ValueError):
            verify.display_sample(log, dict(row, moving=0))

    def test_live_display_checks_first_midpoint_and_excludes_outside_frames(self):
        log = """[shown] update=10 middle=0 us=1000000
[eagl-screen] update=10 source=10 views=1
[eagl-screen] update=11 source=11 views=1
[shown] update=11 middle=1 us=1016667
[shown] update=11 middle=0 us=1033333
[shown] update=12 middle=0 us=1066666
[eagl-screen] update=13 source=13 views=1"""
        stream = dict(first=8, end=12, completed=2, views=1, moving=4)
        report = verify.display_sample(log, stream, live=True)
        self.assertEqual((report["presented"], report["composed"], report["paired_updates"]), (3, 1, 1))
        with self.assertRaises(ValueError):
            verify.display_sample(log, stream)
        for bad in (log.replace("us=1000000", "us=0"), log.replace("us=1000000", "us=1016668"),
                    log.replace("update=11 source=11", "update=14 source=11")):
            with self.assertRaises(ValueError):
                verify.display_sample(bad, stream, live=True)

    def test_display_cannot_credit_repeated_sources_or_simultaneous_midpoints(self):
        log = """[shown] update=11 middle=0 us=1000000
[eagl-screen] update=12 source=12 views=2
[shown] update=12 middle=0 us=1033333
[shown] update=12 middle=1 us=1022222
[shown] update=12 middle=1 us=1011111
[eagl-screen] update=13 source=13 views=1
[shown] update=13 middle=0 us=1066666
[shown] update=13 middle=1 us=1050000"""
        row = dict(first=9, end=13, completed=3, views=3, moving=12)
        self.assertEqual(verify.display_sample(log, row)["paired_updates"], 2)
        for bad in (log.replace("source=13", "source=12"), log.replace("source=13", "source=11"),
                    log.replace("source=12", ""), log.replace("1022222", "1011111")):
            with self.assertRaises(ValueError):
                verify.display_sample(bad, row)

    def test_private_timestamps_are_optional(self):
        log = ("[eagl-stream] first=1 end=92 begun=20 submitted=20 completed=20 failures=0 failed=0 "
               "differences=0 skipped=0 mesh_misses=0 actor_misses=0 particle_misses=0 immediate_misses=0 "
               "quads=0 fast_quads=0 draws=20 triangles=20 hits=3 reused=3 views=0 paired=0 "
               "timed=0 over_budget=0 peak_us=0 total_us=0 "
               "width=32 height=32 samples=2")
        self.assertFalse(verify.stream_sample(log, 1, dict(width=32, height=32, samples=2))["timed"])

    def test_compare_all_updates_including_transient_changes(self):
        trace = [dict(update=i, map=1, level=1, fov=100, shots=1, ammo=7, pad=0, timer=i*2)
                 for i in range(3)]
        verify.compare_game(trace, trace)
        for key in trace[0]:
            with self.assertRaises(ValueError):
                verify.compare_game(trace, [trace[0], dict(trace[1], **{key: 99}), trace[2]])

    def test_scene_comparison_keeps_both_fixed_offsets(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest("Pillow is required for local RGB comparisons")
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "off").mkdir()
            (root / "verify").mkdir()
            scene = Image.new("RGB", (2, 1))
            scene.putpixel((0, 0), (10, 10, 10))
            scene.save(root / "verify/scene-20.png")
            scene.save(root / "off/frame-20.png")
            rows = {20: dict(width=2, height=1)}
            with self.assertRaises(FileNotFoundError):
                verify.compare_scenes(root, rows)
            scene.putpixel((0, 0), (30, 30, 30))
            scene.save(root / "off/frame-22.png")
            verify.compare_scenes(root, rows)
            self.assertEqual(rows[20]["mean_rgb_error"], 0)
            self.assertEqual(rows[20]["follow_up"], 22)
            self.assertEqual(rows[20]["follow_up_rgb_error"], 10)

    def test_strict_and_tolerant_checks_report_all_failures(self):
        frames = {1: dict(pixels=100000, maximum=0, changed=0),
                  2: dict(pixels=100000, maximum=1, changed=1),
                  3: dict(pixels=100000, maximum=1, changed=2),
                  4: dict(pixels=100000, maximum=8, changed=1)}
        self.assertEqual(verify.rgb_failures(frames, True), [2, 3, 4])
        self.assertEqual(verify.rgb_failures(frames, False), [3, 4])

    def test_scene_report_preserves_sparse_differences_and_first_peak(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest("Pillow is required for local RGB comparisons")
        with tempfile.TemporaryDirectory() as temp:
            a, b = Path(temp) / "a.png", Path(temp) / "b.png"
            image = Image.new("RGB", (320, 240))
            image.putpixel((101, 17), (8, 6, 4))
            image.save(a)
            exact = verify.compare_frame(a, a, scene_size=image.size)
            self.assertIsNone(exact["peak"])
            self.assertEqual(exact["absolute_rgb"], 0)
            image.putpixel((101, 17), (8, 4, 5))
            image.putpixel((0, 18), (2, 0, 0))
            image.save(b)
            report = verify.compare_frame(a, b, scene_size=image.size)
            self.assertEqual(report["peak"], dict(x=101, y=17, reference=(8, 6, 4), native=(8, 4, 5)))
            self.assertEqual(report["absolute_rgb"], 5)
            self.assertEqual(report["mean_rgb_error"], 5 / (320 * 240 * 3))
            self.assertEqual(verify.rgb_failures({12: report}, True), [12])
            with self.assertRaisesRegex(ValueError, "Scene size changed"):
                verify.compare_frame(a, b, scene_size=(321, 240))
            Image.new("RGB", image.size).save(b)
            with self.assertRaisesRegex(ValueError, "Empty independent"):
                verify.compare_frame(a, b, scene_size=image.size)

    def test_rgb_comparison_counts_pixels_not_channels(self):
        try:
            from PIL import Image
        except ImportError:
            self.skipTest("Pillow is required for local RGB comparisons")
        with tempfile.TemporaryDirectory() as temp:
            a, b = Path(temp) / "a.png", Path(temp) / "b.png"
            image = Image.new("RGB", (10, 10))
            image.putpixel((2, 3), (2, 3, 4))
            image.save(a)
            image.putpixel((2, 3), (3, 6, 5))
            image.save(b)
            self.assertEqual(verify.compare_frame(a, b), dict(pixels=100, changed=1, maximum=3))
            size = dict(width=10, height=10)
            self.assertEqual(verify.scene_difference(a, b, size), 0.017)
            Image.new("RGB", (10, 10)).save(b)
            with self.assertRaises(ValueError):
                verify.scene_difference(a, b, size)
            with self.assertRaises(ValueError):
                verify.compare_frame(b, a)
