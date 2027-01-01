"""Use synthetic guest memory to exercise Enhanced prop collision checks."""

import subprocess

from tests.native_fixture import NativeFixture, build, case


class PropContactTests(NativeFixture):
    source = "prop_projectiles.cpp"

    def test_triangle_reader_and_excluded_scripts(self) -> None:
        binary = self.exe.with_name("prop_geometry")
        build(binary, "prop_geometry.cpp")
        subprocess.run([binary], check=True)

    test_projectile_contacts_and_fallback = case()
    test_translated_scene_depth_order_and_gap_continuation = NativeFixture.check_module
