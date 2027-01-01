"""Offline Enhanced A/B tests. The launch seam returns generated evidence."""

from contextlib import redirect_stdout
from io import StringIO
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from scripts import benchmark_enhancements as bench


CASE = bench.perf.Checkpoint(name="boat", disc=1, mission=2, start=300, end=450, input="neutral",
            sha256="a" * 64, settings=bench.perf.SETTINGS)


def fake_launch(case, directory, binary, state, *, extra_env):
    (directory / "enhanced-gameplay.png").write_bytes(b"capture")
    lines = ["[enhanced] ARM64 rendering ranges active", "[staticrecomp] shutdown: native=100",
             "dispatch-site pc=800356a0 samples=10"]
    for n in range(300, 451):
        lines.extend([
            f"[enhanced] t=10 width=1920 budget=3.50 gx=3.00 active=1 frames={n} draws=1000 audio=1",
            f"[scenario] update={n} map=1 level=11 shots=0 timer={2*n} ammo=8 pad=0 fov=100",
            "[features] ratio=2 samples=2 wide=1",
            f"[probe] mission=1 active=1 logical={n} shell=0 frames={n} us={n*33367} "
            f"ticks={n*16216200} hz=486000000 gaps50=0 gaps100=0 underruns=0",
            f"[timing] update={n} cpu=17000 wall=33367 guest=33367 wait=1500 "
            "drawable=500 compile=0 gpu=9500 draws=1046 builds=1",
            f"[shown] update={n} middle=0 us={n*33334}",
        ])
        if extra_env["RISING_SUN_PRESENTATION"] in ("2", "3"):
            lines.append(f"[shown] update={n} middle=1 us={n*33334-16667}")
            lines.append(f"[motion] update={n} accepted=8 poses=10 changed=4 pair=1")
        if extra_env["RISING_SUN_PRESENTATION"] == "3":
            lines.append(f"[native-scene] update={n} samples=1 draws=54 poses=4 worker=1")
    return "\n".join(lines)


class BenchmarkTests(unittest.TestCase):
    def test_cumulative_switches(self):
        for stage, disabled in enumerate([3, 2, 1, 0, 0, 0, 0]):
            env = bench.switches(stage)
            self.assertEqual(env.pop("RISING_SUN_BATCH_STATS"), "1")
            self.assertEqual(env.pop("RISING_SUN_PRESENTATION"), "0000123"[stage])
            if stage < 6:
                self.assertEqual(env.pop("RISING_SUN_NO_NATIVE_RENDERER"), "1")
            else:
                self.assertEqual(env.pop("RISING_SUN_SKIN_STATS"), "1")
                self.assertEqual(env.pop("RISING_SUN_MATERIAL_STATS"), "1")
            self.assertEqual(env, {f"RISING_SUN_NO_{key}_OPT": "1"
                                   for key in ["NATIVE", "DISPATCH", "BATCH"][:disabled]})

    def test_callbacks_are_sorted_and_limited_to_the_measured_window(self):
        log = """[shown] update=0 middle=0 us=0
[shown] update=299 middle=1 us=50
[shown] update=301 middle=0 us=1050000
[shown] update=300 middle=0 us=1000000
[shown] update=300 middle=1 us=0
[shown] update=301 middle=1 us=1016667
[shown] update=450 middle=0 us=2000000
[motion] update=300 accepted=8 poses=12 changed=5 pair=1
[motion] update=450 accepted=2 poses=4 changed=0 pair=0
[batch] 299..419 draws=2000 fused=100
[batch] 310..430 draws=1500 fused=10
[batch] 430..550 draws=1000 fused=2"""
        display = bench.presentation(log, CASE)
        self.assertEqual(display["presented_fps"], 40)
        self.assertEqual((display["presented"], display["middle"], display["dropped"]), (3, 1, 1))
        self.assertEqual(display["gap_max_ms"], 33.333)
        self.assertEqual([display[k] for k in ("pairs", "accepted", "poses", "changed")], [1, 8, 12, 5])
        self.assertEqual((display["batch_updates"], display["fused"]), (120, 10))
        self.assertIsNone(bench.presentation("", CASE)["presented_fps"])

    def replay(self, stages, repeat=1, launch=fake_launch, previous=None):
        with tempfile.TemporaryDirectory() as tmp, redirect_stdout(StringIO()):
            root = Path(tmp)
            binary = root / "binary"
            binary.write_bytes(b"same binary")
            args = SimpleNamespace(binary=binary, repeat=repeat, stages=stages, compare=None)
            if previous is not None:
                args.compare = root / "previous.json"
                args.compare.write_text(json.dumps(previous))
            with patch.object(bench.perf, "BUILD", root), patch.object(
                    bench.perf, "launch", side_effect=launch) as mocked:
                status = bench.run(args, [CASE])
            path, = root.glob("enhancements-*/report.json")
            report = json.loads(path.read_text())
            for call, row in zip(mocked.call_args_list, report["runs"], strict=True):
                self.assertEqual(call.args[0]["settings"]["budget"], 350)
                self.assertEqual(call.args[2], binary)
                self.assertEqual(call.kwargs["extra_env"], bench.switches(row["stage"]))
            return status, report

    def test_native_stage_requires_scene_work_in_the_measured_interval(self):
        status, report = self.replay([5, 6])
        self.assertEqual(status, 0)
        reference, native = report["runs"]
        self.assertEqual(reference["display"]["scene_draws"], 0)
        self.assertEqual(native["display"]["worker_draws"], 54 * 150)
        self.assertEqual(native["display"]["scene_poses"], 4 * 150)

        def missing(*args, **kwargs):
            return fake_launch(*args, **kwargs).replace("[native-scene]", "[other]")

        self.assertEqual(self.replay([6], launch=missing)[0], 1)

    def test_eagl_stage_preserves_scene_settings_and_requires_real_submissions(self):
        self.assertEqual(bench.switches(7), dict(bench.switches(6), RISING_SUN_EAGL="native"))
        self.assertEqual(self.replay([7])[0], 1)

        def with_samples(*args, **kwargs):
            return fake_launch(*args, **kwargs) + (
                "\n[eagl] update=304 captured=7 submitted=5 mismatches=0"
                "\n[eagl] update=364 captured=15 submitted=12 mismatches=0")

        status, report = self.replay([7], launch=with_samples)
        self.assertEqual(status, 0)
        self.assertEqual(report["runs"][0]["native_samples"]["eagl"]["submitted"], 12)

    def test_native_samples_ignore_pipeline_builds_and_incomplete_lines(self):
        log = """[materials] pipeline=1
[geometry] update=2 draws=200 vertexHits=155 indexHits=193
[materials] draws=90 native=81 indices=900 native_indices=818
[skin] uploads=90 rejected=1 draws=82 fallback=2 weighted=600 tween=43 indices=6000
[materials] pipeline=0
[geometry] update=3 draws=300 vertexHits=244 indexHits=277
[skin] uploads=101"""
        samples = bench.native_samples(log)
        self.assertEqual(samples["geometry"]["vertexHits"], 244)
        self.assertEqual(samples["materials"]["native_indices"], 818)
        self.assertEqual(samples["skin"]["tween"], 43)
        self.assertEqual(bench.native_samples("[materials] pipeline=1"), {})

    def test_subset_reverses_and_compares_by_case_and_round(self):
        status, report = self.replay([0, 3, 5], repeat=2)
        self.assertEqual(status, 0, [r["errors"] for r in report["runs"]])
        self.assertEqual([r["stage"] for r in report["runs"]], [0, 3, 5, 5, 3, 0])
        smooth = report["runs"][3]
        self.assertTrue(smooth["stage_0"]["parity"])
        self.assertAlmostEqual(smooth["display"]["presented_fps"], 60, places=2)
        self.assertAlmostEqual(smooth["metrics"]["fps"], 29.97, places=2)
        self.assertEqual(smooth["metrics"]["wait_mean"], 1.5)
        self.assertEqual(CASE["settings"]["budget"], 150)
        self.assertEqual(self.replay([5], previous=report)[0], 0)
        # A previous performance.py report does not include stage numbers.
        original = report["runs"][0]
        baseline = dict(runs=[{k: original[k] for k in ("case", "repeat", "metrics")}])
        self.assertEqual(self.replay([5], previous=baseline)[0], 0)
        for mismatch in (dict(input="action-v1"), dict(start=310), dict(sha256="b" * 64)):
            baseline["runs"][0]["case"] = dict(original["case"], **mismatch)
            status, after = self.replay([5], previous=baseline)
            self.assertEqual(status, 1)
            self.assertIn("metrics", after["runs"][0])
            self.assertNotIn("previous", after["runs"][0])

    def test_missing_callbacks_and_duplicate_views_cannot_pass_as_smooth(self):
        def incomplete(*args, **kwargs):
            log = fake_launch(*args, **kwargs)
            return log.replace("[shown] update=312 middle=0 ", "[lost] ").replace("changed=4", "changed=0")
        status, report = self.replay([5], launch=incomplete)
        self.assertEqual(status, 1)
        failed, = report["runs"]
        self.assertEqual(failed["display"]["missing_real"], 1)
        self.assertEqual(failed["display"]["changed"], 0)
        self.assertEqual(len(failed["errors"]), 2)

    def test_launch_failure_and_transient_counter_change_retain_results(self):
        def altered(*args, **kwargs):
            env = kwargs["extra_env"]
            if "RISING_SUN_NO_NATIVE_OPT" in env and "RISING_SUN_NO_BATCH_OPT" not in env:
                raise ValueError("synthetic failure")
            log = fake_launch(*args, **kwargs)
            if env["RISING_SUN_PRESENTATION"] == "2":
                log = log.replace("timer=800 ammo=8", "timer=800 ammo=7")
            return log

        status, report = self.replay([0, 2, 5], launch=altered)
        self.assertEqual(status, 1)
        baseline, failed, smooth = report["runs"]
        self.assertFalse(baseline["errors"])
        self.assertEqual(failed["errors"], ["synthetic failure"])
        self.assertEqual(smooth["stage_0"]["changed"], ["events"])
        self.assertIn("metrics", smooth)
        self.assertEqual(smooth["display"]["middle"], 150)
