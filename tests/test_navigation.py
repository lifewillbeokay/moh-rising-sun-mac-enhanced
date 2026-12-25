"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class NavigationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "navigation"
        src = Path(__file__).with_name("navigation.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", cls.binary], check=True
        )

    def test_buddy_expiry_cooldown_and_bounded_retry(self):
        subprocess.run([self.binary, "contact"], check=True)

    def test_aim_dwell_occlusion_and_safe_sidestep(self):
        subprocess.run([self.binary, "yield"], check=True)

    def test_buddy_session_and_actor_guards(self):
        subprocess.run([self.binary, "buddy-guards"], check=True)

    def test_door_height_and_clearance(self):
        subprocess.run([self.binary, "retreat"], check=True)

    def test_progress_steering_and_retry(self):
        subprocess.run([self.binary, "recovery"], check=True)

    def test_steer_around_obstacle(self):
        subprocess.run([self.binary, "obstacle"], check=True)

    def test_translated_continuations(self):
        src = Path(__file__).resolve().with_name("navigation.cpp")
        build = src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated return paths")
        core = build / "deps/ModernGekko/vendor/dolphin"
        exe = self.binary.with_name("navigation-module")
        subprocess.run(
            ["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
             "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
             "-I", core / "GXRuntime/include", src, "-o", exe], check=True
        )
        subprocess.run([exe, module], check=True)

    def test_reachable_crossings_and_locked_routes(self):
        subprocess.run([self.binary, "routes"], check=True)

    def test_dispatch_and_session_guards(self):
        subprocess.run([self.binary, "guards"], check=True)
