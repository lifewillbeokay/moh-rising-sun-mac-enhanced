"""Exercise the Enhanced CPU hooks with synthetic guest records, without game assets."""

import subprocess
import tempfile
import unittest
from pathlib import Path


class ProgressionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.binary = Path(tmp.name) / "progression"
        src = Path(__file__).with_name("progression.cpp")
        subprocess.run(
            ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", src, "-o", cls.binary], check=True
        )

    def test_message_registration_and_queue_word_layout(self):
        subprocess.run([self.binary, "queue-layout"], check=True)

    def test_distinct_deaths_late_gate_and_relock(self):
        subprocess.run([self.binary, "gates"], check=True)

    def test_consumed_player_checkpoint_only(self):
        subprocess.run([self.binary, "escort"], check=True)

    def test_tank_obstructions_and_track_animation(self):
        subprocess.run([self.binary, "contact"], check=True)

    def test_kitchen_restore_rotation_interaction_and_locks(self):
        subprocess.run([self.binary, "doors"], check=True)

    def test_confirmed_hit_on_either_interrogator_uses_one_timer_and_doorway_event(self):
        subprocess.run([self.binary, "interrogation"], check=True)

    def test_rooftop_hits_interrupt_only_the_rooftop_pair(self):
        subprocess.run([self.binary, "rooftop"], check=True)

    def test_interrogation_requires_live_solo_player_impact_and_waiting_scene(self):
        subprocess.run([self.binary, "interrogation-guards"], check=True)

    def test_cook_handoff_queue_drain_partial_cleanup_and_reload(self):
        subprocess.run([self.binary, "fire"], check=True)

    def test_translated_continuations(self):
        src = Path(__file__).resolve().with_name("progression.cpp")
        build = src.parents[1] / ".build"
        module = build / "module/gGR8E69_recomp.dylib"
        if not module.is_file():
            self.skipTest("Build the game module to check translated return paths")
        core = build / "deps/ModernGekko/vendor/dolphin"
        exe = self.binary.with_name("progression-module")
        subprocess.run(
            ["c++", "-std=c++17", "-DCHECK_GAME_MODULE",
             "-I", core / "Source/Core/Core/PowerPC/StaticRecomp",
             "-I", core / "GXRuntime/include", src, "-o", exe], check=True
        )
        subprocess.run([exe, module], check=True)

    def test_dispatch_and_session_guards(self):
        subprocess.run([self.binary, "guards"], check=True)
