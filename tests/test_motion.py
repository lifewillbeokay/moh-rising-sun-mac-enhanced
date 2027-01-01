"""Exercise scene matching, pacing, framebuffer history and Metal shaders without game content."""

from tests.native_fixture import MetalFixture, case, requires_metal


@requires_metal
class MotionTests(MetalFixture):
    source = "motion.mm"
    flags = (*MetalFixture.flags, "-framework", "QuartzCore")

    test_scene_interpolation_display_and_particle_shader = case()
