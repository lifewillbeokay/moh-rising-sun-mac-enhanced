"""Exercise persistent Metal geometry with synthetic vertices and indices."""

from tests.native_fixture import MetalFixture, case, requires_metal


@requires_metal
class GeometryTests(MetalFixture):
    source = "geometry.mm"
    flags = (*MetalFixture.flags, "-O2")

    def test_geometry_toggles(self) -> None:
        self.exercise("off", RISING_SUN_NO_NATIVE_RENDERER="1")
        self.exercise("off", RISING_SUN_NO_NATIVE_GEOMETRY="1")

    test_native_streams_alignment_collision_restore_and_fallback = case("streams")
    test_resident_page_replacement_and_range_checks = case("eviction")
    test_render_nonzero_offsets_and_replay_after_reset = case("render")
