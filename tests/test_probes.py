"""Exercise Enhanced collision query hooks on synthetic geometry."""

from pathlib import Path
import subprocess
import tempfile
import unittest


class CollisionProbeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "probes"
        cls.source = Path(__file__).resolve().with_name("probes.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", cls.source, "-o", cls.binary],
            check=True,
        )

    def test_lower_ray_range_and_floor_guard(self):
        subprocess.run([self.binary, "rays"], check=True)

    def test_nearest_hit_across_world_and_prop(self):
        subprocess.run([self.binary, "mixed"], check=True)

    def test_enemy_muzzle_recovery_and_ownership_guards(self):
        subprocess.run([self.binary, "muzzle"], check=True)

    def test_player_impacts_follow_launch_ray_and_ignore_stale_shots(self):
        subprocess.run([self.binary, "player-impact"], check=True)

    def test_dispatch_and_session_guards(self):
        subprocess.run([self.binary, "guards"], check=True)

    def test_translated_game_probes(self):
        build = self.source.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to exercise translated probe callers")
        core = build / "deps/ModernGekko/vendor/dolphin"
        exe = self.binary.with_name("probes-module")
        subprocess.run(
            ["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
             "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
             "-I", core / "GXRuntime/include", self.source, "-o", exe],
            check=True,
        )
        subprocess.run([exe, module], check=True)
