"""Exercise synthetic EAGL records and the native Metal vertex path."""

from tests.native_fixture import MetalFixture, requires_metal


@requires_metal
class SkinningTests(MetalFixture):
    source = "skinning.mm"

    def test_palette_capture_gpu_skinning_and_replay(self) -> None:
        for flag in ("RISING_SUN_NO_NATIVE_RENDERER", "RISING_SUN_NO_NATIVE_SKINNING"):
            self.invoke("disabled", **{flag: "1"}).check_returncode()
        self.exercise()
