"""Exercise the Enhanced capacity hooks on synthetic GR8E69 memory."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class SoldierCapacityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "soldier_capacity"
        src = Path(__file__).with_name("soldier_capacity.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", cls.binary], check=True
        )

    def test_cold_setup_grows_all_three_pools_before_publishing(self):
        subprocess.run([self.binary, "cold"], check=True)

    def test_restored_capacity_and_quick_restart_follow_guest_storage(self):
        subprocess.run([self.binary, "restores"], check=True)

    def test_modes_dispatch_and_reserve_arguments(self):
        subprocess.run([self.binary, "guards"], check=True)

    def test_short_arena_partial_setup_and_live_pools_stay_at_original_limit(self):
        subprocess.run([self.binary, "partial"], check=True)
