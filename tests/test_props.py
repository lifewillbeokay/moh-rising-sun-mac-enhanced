"""Check Enhanced static-object avoidance with synthetic world volumes."""

from tests.native_fixture import NativeFixture, case


class StaticPropTests(NativeFixture):
    source = "props.cpp"

    test_swept_sphere_rotation_corners_and_grazing = case("sweep")
    test_escape_and_upper_body_clearance = case("escape")
    test_static_prefix_and_box_extents = case("limits")
    test_disabled_volume_and_scene_guards = case("guards")
    test_generator_steering_and_standing_agree = case("compound")
    test_rotated_aircraft_pieces_and_clear_gaps = case("aircraft")
