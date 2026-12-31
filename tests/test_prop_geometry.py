"""Use synthetic guest memory to exercise Enhanced prop collision checks."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class PropContactTests(unittest.TestCase):
    def run_fixture(self, name, *extra, args=()):
        with tempfile.TemporaryDirectory() as folder:
            exe = Path(folder) / name
            source = Path(__file__).with_name(f"{name}.cpp")
            subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *extra, source, "-o", exe],
                check=True,
            )
            subprocess.run([exe, *args], check=True)

    def test_triangle_reader_and_excluded_scripts(self):
        self.run_fixture("prop_geometry")

    def test_projectile_contacts_and_fallback(self):
        self.run_fixture("prop_projectiles")

    def test_translated_scene_depth_order_and_gap_continuation(self):
        build = Path(__file__).resolve().parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to exercise the original collision routines")
        core = build / "deps/ModernGekko/vendor/dolphin"
        self.run_fixture(
            "prop_projectiles",
            "-DCHECK_GAME_MODULE",
            "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
            "-I", core / "GXRuntime/include",
            args=(module,),
        )
