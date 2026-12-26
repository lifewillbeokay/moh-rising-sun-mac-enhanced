"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class BehaviorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "behavior"
        src = Path(__file__).with_name("behavior.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", cls.binary], check=True
        )

    def test_delayed_sound_context_and_source_lifetime(self):
        subprocess.run([self.binary, "hearing"], check=True)

    def test_sound_pool_layout_and_event_ownership(self):
        subprocess.run([self.binary, "events"], check=True)

    def test_close_unsuppressed_player_gunfire(self):
        subprocess.run([self.binary, "gunfire"], check=True)

    def test_gun_relative_distance(self):
        subprocess.run([self.binary, "gunner"], check=True)

    def test_hotel_tank_arrival_and_marker_range(self):
        subprocess.run([self.binary, "arrival"], check=True)

    def test_hotel_tank_location_aim_and_guards(self):
        subprocess.run([self.binary, "tank"], check=True)

    def test_buddy_zone_order_duplicates_and_restore(self):
        subprocess.run([self.binary, "zones"], check=True)

    def test_translated_continuations(self):
        src = Path(__file__).resolve().with_name("behavior.cpp")
        build = src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated return paths")
        core = build / "deps/ModernGekko/vendor/dolphin"
        exe = self.binary.with_name("behavior-module")
        subprocess.run(
            ["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
             "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
             "-I", core / "GXRuntime/include", src, "-o", exe], check=True
        )
        subprocess.run([exe, module], check=True)

    def test_dispatch_and_session_guards(self):
        subprocess.run([self.binary, "guards"], check=True)
