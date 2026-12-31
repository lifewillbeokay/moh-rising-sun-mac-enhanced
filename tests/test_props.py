"""Check Enhanced static-object avoidance with synthetic world volumes."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class StaticPropTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.exe = Path(temp.name) / "props"
        source = Path(__file__).with_name("props.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", source, "-o", cls.exe],
            check=True,
        )

    def test_swept_sphere_rotation_corners_and_grazing(self):
        subprocess.run([self.exe, "sweep"], check=True)

    def test_escape_and_upper_body_clearance(self):
        subprocess.run([self.exe, "escape"], check=True)

    def test_static_prefix_and_box_extents(self):
        subprocess.run([self.exe, "limits"], check=True)

    def test_disabled_volume_and_scene_guards(self):
        subprocess.run([self.exe, "guards"], check=True)

    def test_generator_steering_and_standing_agree(self):
        subprocess.run([self.exe, "compound"], check=True)

    def test_rotated_aircraft_pieces_and_clear_gaps(self):
        subprocess.run([self.exe, "aircraft"], check=True)
