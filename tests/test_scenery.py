"""Read-only collision queries on a small, synthetic streamed compartment."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class SceneryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.exe = Path(temp.name) / "scenery"
        source = Path(__file__).with_name("scenery.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", source, "-o", cls.exe],
            check=True,
        )

    def test_full_sweep_corner_grazing_and_escape(self):
        subprocess.run([self.exe, "path"], check=True)

    def test_raised_geometry_and_pass_through_materials(self):
        subprocess.run([self.exe, "pose"], check=True)

    def test_clipped_muzzles_in_both_directions_and_clear_openings(self):
        subprocess.run([self.exe, "muzzle"], check=True)

    def test_oblique_fire_through_shared_triangle_edges(self):
        subprocess.run([self.exe, "oblique"], check=True)

    def test_bullet_materials_and_incomplete_compartments(self):
        subprocess.run([self.exe, "bullet-materials"], check=True)

    def test_surface_stride_and_trailing_group_bounds(self):
        subprocess.run([self.exe, "limits"], check=True)

    def test_streaming_boundaries_and_invalid_records(self):
        subprocess.run([self.exe, "hierarchy"], check=True)
