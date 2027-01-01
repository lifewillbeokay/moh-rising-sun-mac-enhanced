"""Read-only body handoff and streaming on synthetic GR8E69 records."""

from tests.native_fixture import NativeFixture, case


class BodyTrackingTests(NativeFixture):
    source = "body_tracking.cpp"
    standard = 20
    flags = ("-O1",)

    test_world_pose_stability_reprojection_and_culling = case("pose")
    test_nearest_sixteen_reselect_when_camera_turns = case("selection")
    test_full_cache_protects_visible_and_prefers_old_distant_copies = case("replacement")
    test_routed_callers_registers_and_direct_play_gates = case("hooks")
    test_settling_release_unlink_reuse_and_read_only = case("lifecycle")
    test_identity_revive_and_death_guards = case("guards")
    test_eviction_reinsertion_rewind_and_world_loss = case("streaming")
    test_floor_support_ambiguity_and_malformed_records = case("support")
