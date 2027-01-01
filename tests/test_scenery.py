"""Read-only collision queries on a small, synthetic streamed compartment."""

from tests.native_fixture import NativeFixture, case


class SceneryTests(NativeFixture):
    source = "scenery.cpp"

    test_full_sweep_corner_grazing_and_escape = case("path")
    test_raised_geometry_and_pass_through_materials = case("pose")
    test_clipped_muzzles_in_both_directions_and_clear_openings = case("muzzle")
    test_oblique_fire_through_shared_triangle_edges = case("oblique")
    test_bullet_materials_and_incomplete_compartments = case("bullet-materials")
    test_surface_stride_and_trailing_group_bounds = case("limits")
    test_streaming_boundaries_and_invalid_records = case("hierarchy")
