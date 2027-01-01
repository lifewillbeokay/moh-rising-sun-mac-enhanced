"""Synthetic trace comparisons for Enhanced single-player replays."""

import unittest
from unittest.mock import patch

from scripts import campaign as c


class CampaignTests(unittest.TestCase):
    def setUp(self):
        self.case = c.perf.Checkpoint(disc=1, sha256="0" * 64, name="pistol", input="neutral", start=100, end=300, mission=5,
                         settings=dict(fov=100))
        self.log = "".join(
            f"[scenario] update={i} map=1 level=4 shots=12 timer={i} ammo=2 pad=0 fov=100\n"
            f"[campaign] update={i} ratio=2 seed=0 valid=1 x=1 y=0 z=-2 yaw=0 pitch=0 "
            "actors=2 living=2 friendly=1 moving=1 cover=0 decisions=81 positions=33 "
            "buttons=0 sticks=0 pressure=0\n" for i in range(100, 301))

    def test_first_different_actor_update(self):
        before = c.trace(self.log, self.case, 2, 0)
        after = [row.copy() for row in before]
        after[7][c.FIELDS.index("decisions")] = 88
        self.assertIn("update 107, decisions", c.compare(before, after) or "")
        self.assertNotEqual(c.fingerprint(before), c.fingerprint(after))
        self.assertIsNone(c.compare(before, before))

    def test_invalid_or_incomplete_evidence(self):
        for bad in ("ratio=0", "valid=0", "seed=5", "level=7", "update=1", "fov=110"):
            field = bad.split("=")[0]
            log = self.log.replace(next(x for x in self.log.split() if x.startswith(field + "=")), bad, 1)
            with self.assertRaises(ValueError):
                c.trace(log, self.case, 2, 0)

    def test_seed_requires_game_input(self):
        case = c.plan(self.case, 30, 151)
        self.assertEqual((case["end"], case["input"]), (250, "action-v1"))
        self.assertEqual(self.case["input"], "neutral")
        log = self.log.replace("seed=0", "seed=30")
        with self.assertRaises(ValueError):
            c.trace(log, case, 2, 30)
        self.assertEqual(len(c.trace(log.replace("pressure=0", "pressure=40"), case, 2, 30)), 151)
        with self.assertRaises(ValueError):
            c.plan(self.case, 0, 202)

    def test_isolated_launch(self):
        case = dict(self.case, sha256="0" * 64)
        with patch.object(c.perf, "launch", return_value=self.log) as launch:
            c.replay(case, 2, 0, "app", "private", True)
        env = launch.call_args.kwargs["extra_env"]
        self.assertEqual(env["RISING_SUN_OFFSCREEN"], "1")
        self.assertEqual(env["RISING_SUN_EAGL"], "direct")
