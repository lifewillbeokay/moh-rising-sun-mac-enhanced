"""Synthetic replay logs only. Never launch the game."""

from contextlib import ExitStack, redirect_stderr, redirect_stdout
from io import StringIO
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from scripts import benchmark_continuity as ab


CASE = dict(name="boat", disc=1, mission=2, input="action-v1", start=300, end=450,
            settings=ab.perf.SETTINGS, sha256="a" * 64)


def fixture(extra=0):
    lines = ["[test-audio] muted=1", "[enhanced] ARM64 rendering ranges active", "[staticrecomp] shutdown: native=10",
             "dispatch-site pc=800356a0 samples=10", "[eagl-live] begin=1 checked=2 update=296 width=1920 height=1344 samples=2"]
    for n in range(298, 451):
        lines.extend([
            f"[enhanced] t=5 width=1920 budget=3.50 gx=3.00 active=1 frames={n} draws=500 audio=1",
            f"[scenario] update={n} map=1 level=11 shots=1 timer={n*2} ammo=5 pad=7 fov=100 mountedShot=0",
            f"[campaign] update={n} ratio=2 seed=0 valid=1 x=1 y=2 z=3 yaw=0 pitch=0 actors=2 "
            "living=2 friendly=1 moving=1 cover=0 decisions=9 positions=4 buttons=2 sticks=1 pressure=3",
            "[features] ratio=2 samples=2 wide=1",
            f"[probe] mission=1 active=1 logical={n} shell=0 frames={n} us={n*33367} ticks={n*16216200} "
            "hz=486000000 gaps50=2 gaps100=0 underruns=0",
            f"[timing] update={n} cpu=17000 wall=33367 guest=33367 wait=1500 "
            "drawable=500 compile=0 gpu=9500 draws=1046 builds=1",
            f"[eagl-play] update={n} registered={n} submitted={n} draws={n*10} views={n*extra} moving={n*extra} "
            f"bursts={n*5} batched={n} bridged=0 packet_errors=0 errors=0",
            f"[eagl-motion] tick={n} actors=2 rigid=1 held=7 paired={extra}",
            f"[eagl-compose] update={n} source={n} views={extra}",
            f"[eagl-dispatch] update={n} enqueue={n*40000-30000}",
            f"[shown] update={n} middle=0 us={n*40000}",
        ])
        if extra:
            lines.append(f"[shown] update={n} middle=1 us={n*40000-20000}")
    return "\n".join(lines)


class ContinuityTests(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        stack.enter_context(redirect_stdout(StringIO()))
        stack.enter_context(redirect_stderr(StringIO()))
        self.root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        self.output = self.root / "campaign"
        self.before, self.after = self.root / "before", self.root / "after"
        for binary in (self.before, self.after):
            binary.write_bytes(b"[test-audio] muted=%u " + binary.name.encode())
        stack.enter_context(patch.object(ab.perf, "BUILD", self.root))
        stack.enter_context(patch.object(ab.perf, "digest", side_effect=lambda p:
                            CASE["sha256"] if p.suffix == ".sav" else self.digest(p)))
        self.library = stack.enter_context(patch.object(ab.perf, "library", return_value=[CASE]))
        self.launch = stack.enter_context(patch.object(ab.perf, "launch", side_effect=self.replay))
        self.args = ["boat", "--output", str(self.output), "--before", str(self.before), "--after", str(self.after)]

    digest = staticmethod(ab.perf.digest)

    def replay(self, case, directory, binary, state, *, extra_env):
        self.assertEqual(case["settings"], dict(ab.perf.SETTINGS, budget=350))
        self.assertEqual(extra_env, dict(RISING_SUN_TEST_MUTE="1", RISING_SUN_EAGL="direct",
                                         RISING_SUN_CAMPAIGN_RATIO="2", RISING_SUN_CAMPAIGN_SEED="0",
                                         RISING_SUN_PRESENTATION="3", RISING_SUN_MOTION_REPORT="1"))
        log = fixture(int(binary == self.after))
        (directory / "boot.log").write_text(log)
        (directory / "enhanced-gameplay.png").write_bytes(b"capture")
        return log

    def report(self):
        return json.loads((self.output / "report.json").read_text())

    def test_order_pooling_and_verified_resume(self):
        self.assertEqual(ab.main(self.args + ["--repeat", "2"]), 0)
        self.assertEqual([call.args[2] for call in self.launch.call_args_list],
                         [self.before, self.after, self.after, self.before])
        r = self.report()
        self.assertEqual(r["pairs"]["boat-2"]["order"], "BA")
        self.assertEqual(r["pooled"]["action-v1-A"]["presented_fps"], 25)
        b = r["pooled"]["action-v1-B"]
        self.assertEqual((b["paired"], b["presented_fps"], b["lead_p95_ms"], b["gap_p95_ms"]), (300, 50, 30, 20))
        self.assertEqual((b["worst_second_fps"], b["longest_without_shown_extra"], b["incomplete_runs"]),
                         (50, 0, 0))
        self.assertEqual(r["runs"]["boat-1-B"]["renderer"]["actors"], 300)
        self.assertFalse(list(self.output.rglob("*.png")))
        self.assertEqual(ab.main(self.args), 0)
        self.assertEqual(self.launch.call_count, 4)
        (self.output / "boat-1-A.log").write_text("interrupted")
        with self.assertRaises(SystemExit):
            ab.main(["--report-only", "--output", str(self.output)])
        self.assertEqual(self.launch.call_count, 4)
        self.assertEqual(ab.main(self.args), 0)
        self.assertEqual(self.launch.call_count, 5)
        self.after.write_bytes(b"[test-audio] muted=%u changed")
        with self.assertRaises(SystemExit):
            ab.main(self.args)

    def test_prerequisites_and_trace_transients(self):
        self.after.write_bytes(b"no verified mute support")
        with self.assertRaises(SystemExit):
            ab.main(self.args)
        self.launch.assert_not_called()
        log = fixture(1)
        case = ab.campaign.plan(CASE, 0, None)
        for field in ("muted=1", "packet_errors=0", "seed=0", "ratio=2", "samples=2"):
            with self.assertRaises(ValueError):
                ab.measure(log.replace(field, field[:-1] + "9"), case, ab.new_pool())
        before = ab.measure(log, case, ab.new_pool())[1]
        for field in ("mountedShot", "pressure", "decisions", "pad"):
            change = "\n".join(s.replace(field + "=", field + "=9") if "update=350 " in s else s
                               for s in log.splitlines())
            after = ab.measure(change, case, ab.new_pool())[1]
            self.assertIn("update 350", ab.compare(before, after))

    def test_composed_and_shown_are_independent(self):
        log = fixture(1)
        d = ab.presentation(log.replace("us=12000000", "us=0"), CASE, ab.new_pool())
        self.assertEqual((d["missing_timestamps"], d["real_without_timestamp"], d["paired"]), (1, 1, 150))
        self.assertFalse(d["timestamps_complete"])
        with self.assertRaisesRegex(ValueError, "out-of-order"):
            ab.presentation(log.replace("us=12000000", "us=11900000"), CASE, ab.new_pool())
        with self.assertRaisesRegex(ValueError, "composition"):
            ab.presentation(log.replace("update=302 source", "update=301 source"), CASE, ab.new_pool())

    def test_rolling_second_uses_display_time_within_each_replay(self):
        shown = [(i * 16667, i // 2, 0) for i in range(61)]
        self.assertIsNone(ab.worst_second(shown[:-1]))
        self.assertAlmostEqual(ab.worst_second(shown)["fps"], 60, places=2)
        pool = ab.new_pool()
        for start in (300, 400):
            ab.presentation(fixture(1), dict(start=start, end=start+20), pool)
        self.assertIsNone(ab.pooled(pool)["worst_second_fps"])

    def test_sustained_loss_can_hide_in_average(self):
        def replay(case, directory, binary, state, *, extra_env):
            log = self.replay(case, directory, binary, state, extra_env=extra_env)
            if binary == self.after:
                for n in range(346, 376):
                    log = log.replace(f"source={n} views=1", f"source={n} views=0")
                    log = log.replace(f"[shown] update={n} middle=1 us={n*40000-20000}", "")
                (directory / "boot.log").write_text(log)
            return log
        self.launch.side_effect = replay
        self.assertEqual(ab.main(self.args + ["--min-rolling-fps", "40"]), 1)
        report = self.report()
        d = report["runs"]["boat-1-B"]["display"]
        self.assertTrue(d["timestamps_complete"])
        self.assertGreater(d["presented_fps"], 40)
        self.assertEqual(d["worst_second"], dict(fps=25, first=345, last=370))
        self.assertEqual(d["longest_without_shown_extra"], dict(first=346, last=375, updates=30))
        self.assertEqual((d["gap_max_ms"], d["gaps_over_25ms"]), (40, 30))
        self.assertIn("345–370", report["pairs"]["boat-1"]["errors"][0])
        args = ["--report-only", "--output", str(self.output), "--min-rolling-fps"]
        self.assertEqual(ab.main(args + ["25"]), 0)
        for bad in ("0", "nan", "inf"):
            with self.assertRaises(SystemExit):
                ab.main(args + [bad])
        self.assertEqual(self.launch.call_count, 2)

    def test_missing_or_repeated_timestamps_cannot_certify_pacing(self):
        log = fixture(1)
        d = ab.presentation(log.replace("us=12020000", "us=0"), CASE, ab.new_pool())
        self.assertFalse(d["timestamps_complete"])
        self.assertIsNone(d["longest_without_extra"])
        self.assertEqual(d["longest_without_shown_extra"], dict(first=301, last=301, updates=1))
        d = ab.presentation(log.replace("us=12020000", "us=12000000"), CASE, ab.new_pool())
        self.assertFalse(d["timestamps_complete"])

        def replay(case, directory, binary, state, *, extra_env):
            log = self.replay(case, directory, binary, state, extra_env=extra_env)
            log = "\n".join(line.split(" us=")[0] + " us=0" if line.startswith("[shown]") else line
                            for line in log.splitlines())
            (directory / "boot.log").write_text(log)
            return log
        self.launch.side_effect = replay
        self.assertEqual(ab.main(self.args + ["--max-without-extra", "0"]), 0)
        pooled = self.report()["pooled"]["action-v1-B"]
        self.assertEqual(pooled["incomplete_runs"], 1)
        for key in ("presented_fps", "worst_second_fps", "longest_without_shown_extra", "gap_max_ms"):
            self.assertIsNone(pooled[key])
        self.assertEqual(ab.main(self.args + ["--min-rolling-fps", "1"]), 1)
        self.assertIn("complete display timestamps", self.report()["pairs"]["boat-1"]["errors"][0])

    def test_contiguous_stall_limit_applies_to_candidate_only(self):
        # Only the three consecutive misses should exceed a limit of two.
        def replay(case, directory, binary, state, *, extra_env):
            log = self.replay(case, directory, binary, state, extra_env=extra_env)
            if binary == self.after:
                for n in (301, 310, 311, 312, 449):
                    log = log.replace(f"source={n} views=1", f"source={n} views=0")
                    log = log.replace(f"[shown] update={n} middle=1 us={n*40000-20000}", "")
                (directory / "boot.log").write_text(log)
            return log
        self.launch.side_effect = replay
        self.assertEqual(ab.main(self.args + ["--max-without-extra", "2"]), 1)
        report = self.report()
        self.assertIn("3 updates", report["pairs"]["boat-1"]["errors"][0])
        self.assertEqual(report["runs"]["boat-1-A"]["display"]["longest_without_extra"]["updates"], 150)
        args = ["--report-only", "--output", str(self.output), "--max-without-extra"]
        self.assertEqual(ab.main(args + ["3"]), 0)
        self.assertEqual(ab.main(args + ["0"]), 1)
        with self.assertRaises(SystemExit):
            ab.main(args + ["-1"])
        self.assertEqual(self.launch.call_count, 2)

    def test_body_observer_must_run_on_b_only(self):
        def replay(case, directory, binary, state, *, extra_env):
            switches = dict(extra_env)
            enabled = switches.pop("RISING_SUN_PERSISTENT_BODIES", None)
            self.assertEqual(enabled, "1" if binary == self.after else None)
            log = self.replay(case, directory, binary, state, extra_env=switches)
            if enabled:
                log += "\n[bodies] tick=330 deaths=1 captured=1 unlinked=1 frozen=1 visible=1"
            (directory / "boot.log").write_text(log)
            return log
        self.launch.side_effect = replay
        self.assertEqual(ab.main(self.args + ["--bodies", "--order", "BA"]), 0)
        self.assertEqual(self.report()["runs"]["boat-1-B"]["bodies"]["visible"], 1)
        self.assertNotIn("bodies", self.report()["runs"]["boat-1-A"])
        with self.assertRaises(SystemExit):
            ab.main(self.args + ["--order", "BA"])

    def queue_replay(self, case, directory, binary, state, *, extra_env):
        switches = dict(extra_env)
        enabled = switches.pop("RISING_SUN_SHORT_QUEUE", None) == "1"
        log = self.replay(case, directory, binary, state, extra_env=switches)
        log += "\n" + "\n".join(f"[eagl-raster] update={n} width=1920 short_queue={int(enabled)} "
                                 f"early_trim={int(enabled and n in (299, 310, 449, 450))}"
                                 for n in range(299, 451))
        (directory / "boot.log").write_text(log)
        return log

    def test_short_queue_controls_same_build_in_both_orders_and_resume(self):
        self.launch.side_effect = self.queue_replay
        args = self.args + ["--short-queue"]
        with self.assertRaises(SystemExit):
            ab.main(args)
        self.after.write_bytes(self.before.read_bytes())
        for switch in ("--offscreen", "--bodies"):
            with self.assertRaises(SystemExit):
                ab.main(args + [switch])
        self.assertEqual(ab.main(args + ["--repeat", "2"]), 0)
        runs = self.report()["runs"]
        self.assertEqual(runs["boat-2-A"]["queue"], dict(enabled=False, warmup_trims=0, trims=0))
        self.assertEqual(runs["boat-2-B"]["queue"], dict(enabled=True, warmup_trims=1, trims=2))
        self.assertEqual(ab.main(["--report-only", "--output", str(self.output)]), 0)
        flags = [call.kwargs["extra_env"].get("RISING_SUN_SHORT_QUEUE") for call in self.launch.call_args_list]
        self.assertEqual(flags, [None, "1", "1", None])
        with self.assertRaises(SystemExit):
            ab.main(args[:-1])

    def test_short_queue_requires_verified_mode(self):
        case = dict(start=1, end=2)
        log = "[eagl-raster] update=1 short_queue=1 early_trim=0"
        for bad in ("", log + "\n" + log, log.replace("queue=1", "queue=0"), log.split(" early")[0]):
            with self.assertRaises(ValueError):
                ab.queue_observations(bad, case, True)
        with self.assertRaises(ValueError):
            ab.queue_observations("[eagl-raster] update=1 short_queue=0 early_trim=1", case, False)

    def test_short_queue_keeps_incomplete_pairs_for_diagnosis(self):
        def replay(case, directory, binary, state, *, extra_env):
            log = self.queue_replay(case, directory, binary, state, extra_env=extra_env)
            if "RISING_SUN_SHORT_QUEUE" in extra_env:
                log = log.replace("enqueue=11970000", "enqueue=0")
            else:
                log = log.replace("us=12000000", "us=0")
            (directory / "boot.log").write_text(log)
            return log

        self.after.write_bytes(self.before.read_bytes())
        self.launch.side_effect = replay
        self.assertEqual(ab.main(self.args + ["--short-queue"]), 1)
        report = self.report()
        self.assertNotIn("pooled", report)
        self.assertEqual(len(report["pairs"]["boat-1"]["errors"]), 2)
        self.assertEqual(ab.main(["--report-only", "--output", str(self.output)]), 1)
        self.assertEqual(self.launch.call_count, 2)

    def test_default_missions_and_optional_stress(self):
        self.library.return_value = [dict(CASE, mission=i, name=n, disc=1 if i < 7 else 2)
                                     for i, n in enumerate(ab.MISSIONS, 1)] + [
            dict(CASE, name="idle-slot3-fire", input="sustained-v1"), dict(CASE, name="pearl-slot2", input="neutral")]
        self.launch.side_effect = KeyboardInterrupt
        with self.assertRaises(KeyboardInterrupt):
            ab.main(self.args[1:] + ["--order", "BA", "--stress", "idle-slot3-fire", "pearl-slot2"])
        self.assertEqual(self.launch.call_args.args[2], self.after)
        names = self.library.call_args.args[1]
        self.assertEqual(len(names), 11)
        self.assertEqual(names[-2:], ["idle-slot3-fire", "pearl-slot2"])

    def test_selected_scale_and_actual_raster_are_independent(self):
        def replay(case, directory, binary, state, *, extra_env):
            self.assertEqual(case["settings"]["scale"], 4)
            log = fixture(1).replace("width=1920", "width=2560").replace("height=1344", "height=1792")
            if binary == self.after:
                log += "\n" + "\n".join(f"[eagl-raster] update={n} width={1920 if n < 400 else 1440}"
                                        for n in range(299, 451))
            (directory / "boot.log").write_text(log)
            (directory / "enhanced-gameplay.png").write_bytes(b"capture")
            return log

        self.launch.side_effect = replay
        self.assertEqual(ab.main(self.args + ["--scale", "4"]), 0)
        r = self.report()["runs"]
        self.assertNotIn("raster_widths", r["boat-1-A"]["renderer"])
        self.assertEqual(r["boat-1-B"]["renderer"]["raster_widths"], {"1920": 100, "1440": 50})
        self.assertEqual(ab.perf.SETTINGS["scale"], 3)


if __name__ == "__main__":
    unittest.main()
