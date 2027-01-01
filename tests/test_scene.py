"""Exercise independent Metal scene submission, timing, synchronization and fallback."""

from tests.native_fixture import MetalFixture, requires_metal


@requires_metal
class NativeSceneTests(MetalFixture):
    source = "scene.mm"
    flags = (*MetalFixture.flags, "-framework", "QuartzCore")
    timeout = 30

    def test_native_scene_submission_and_pacing(self) -> None:
        self.exercise()
        self.invoke(RISING_SUN_NO_NATIVE_RENDERER="1").check_returncode()
