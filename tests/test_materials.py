"""Compare native surface shaders with synthetic fixed-point material samples."""

import unittest

if __package__:
    from .native_fixture import MetalFixture, case, requires_metal
else:
    from native_fixture import MetalFixture, case, requires_metal


@requires_metal
class MaterialTests(MetalFixture):
    source = "materials.mm"
    flags = (*MetalFixture.flags, "-O2")

    def test_material_opt_out(self) -> None:
        for flag in ("RISING_SUN_NO_NATIVE_RENDERER", "RISING_SUN_NO_NATIVE_MATERIALS", "RISING_SUN_NO_NATIVE_OPT"):
            with self.subTest(switch=flag):
                self.invoke("off", **{flag: "1"}).check_returncode()

    test_specialized_shaders_and_unrecognized_programs = case()


if __name__ == "__main__":
    unittest.main()
