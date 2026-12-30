"""Optional muted integration tests with the player's own images and gameplay states."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest


BUILD = Path(__file__).resolve().parents[1] / ".build"
APP = BUILD / "Rising Sun Enhanced.app"
INPUTS = ("RISING_SUN_DISC1", "RISING_SUN_DISC2", "RISING_SUN_STATE1", "RISING_SUN_STATE2")


@unittest.skipUnless(all(os.getenv(key) for key in INPUTS), "Requires two images and two tagged states")
class DiscRestoreTests(unittest.TestCase):
    def replay(self, boot, target, single=False):
        first, second, state1, state2 = (Path(os.environ[key]).resolve() for key in INPUTS)
        images = [first] if single else [first, second]
        with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
            slot = Path(tmp) / ("GR8E69-quick.sav" if target == 1 else "GR8E69-slot-1.sav")
            shutil.copyfile(state1 if target == 1 else state2, slot)
            with slot.open("rb") as stream:
                self.assertEqual(stream.read(16)[12:16], f"RSD{target}".encode())
            env = {k: v for k, v in os.environ.items() if not k.startswith("RISING_SUN_")}
            env.update(RISING_SUN_OFFSCREEN="1", RISING_SUN_TEST_MUTE="1", RISING_SUN_TEST_DIR=tmp,
                       RISING_SUN_BENCH="1", RISING_SUN_PROFILE="1", RISING_SUN_SCALE="1",
                       RISING_SUN_DECK_STATE=str(slot))
            if boot == 2:
                env["RISING_SUN_SECOND_DISC"] = "1"
            run = subprocess.run([APP / "Contents/MacOS/RisingSun", "--smoke", "18", *images],
                                 env=env, capture_output=True, timeout=75, check=True)
            log = run.stderr.decode(errors="replace")
        self.assertIn("[test-audio] muted=1", log)
        mounts = re.findall(r"^\[disc\] mounted=(\d) paired=(\d) restore=(\d)", log, re.M)
        if single:
            self.assertEqual(mounts, [("1", "0", "0")])
            self.assertIn("State restore rejected. Insert Disc 2", log)
            self.assertNotIn("released_undo_bytes=", log)
            return
        self.assertEqual(mounts, [(str(boot), "1", "0"), (str(target), "1", "1")])
        self.assertIn("released_undo_bytes=", log)
        after = log.split("released_undo_bytes=", 1)[1]
        updates = re.findall(r"^\[scenario\] update=(\d+) map=1 level=(\d+)", after, re.M)
        self.assertGreater(len(set(updates)), 30)
        levels = {"1", "11", "2", "3", "4", "5"} if target == 1 else {"7", "8", "9"}
        self.assertIn(updates[0][1], levels)

    def test_disc_two_state_on_disc_one(self):
        self.replay(1, 2)

    def test_disc_one_state_on_disc_two(self):
        self.replay(2, 1)

    def test_missing_second_image_preserves_first(self):
        self.replay(1, 2, single=True)
