"""Read-only body handoff and streaming on synthetic GR8E69 records."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class BodyTrackingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.exe = Path(temp.name) / "body_tracking"
        source = Path(__file__).with_name("body_tracking.cpp")
        subprocess.run(
            ["c++", "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror", source, "-o", cls.exe],
            check=True,
        )

    def test_world_pose_stability_reprojection_and_culling(self):
        subprocess.run([self.exe, "pose"], check=True)

    def test_nearest_sixteen_reselect_when_camera_turns(self):
        subprocess.run([self.exe, "selection"], check=True)

    def test_full_cache_protects_visible_and_prefers_old_distant_copies(self):
        subprocess.run([self.exe, "replacement"], check=True)

    def test_routed_callers_registers_and_direct_play_gates(self):
        subprocess.run([self.exe, "hooks"], check=True)

    def test_settling_release_unlink_reuse_and_read_only(self):
        subprocess.run([self.exe, "lifecycle"], check=True)

    def test_identity_revive_and_death_guards(self):
        subprocess.run([self.exe, "guards"], check=True)

    def test_eviction_reinsertion_rewind_and_world_loss(self):
        subprocess.run([self.exe, "streaming"], check=True)

    def test_floor_support_ambiguity_and_malformed_records(self):
        subprocess.run([self.exe, "support"], check=True)
