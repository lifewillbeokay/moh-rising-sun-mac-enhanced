"""Synthetic timings and private state library validation, without game data."""

from pathlib import Path
import tempfile
import unittest

from scripts import performance as perf


def fixture():
    case = dict(name="boat", disc=1, mission=2, start=300, end=500, input="action-v1")
    lines = ["[enhanced] ARM64 rendering ranges active"]
    for n in range(260, 510):
        lines.extend([
            f"[enhanced] t=15 width=1920 budget=1.50",
            f"[scenario] update={n} map=1 level=11 shots={int(n > 387)} timer={2*n} "
            f"ammo={8-int(n > 387)} pad={7 if n >= 387 else 0} fov=100",
            "[features] ratio=2 samples=2 wide=1",
            f"[probe] mission=1 active=1 logical={n} shell=0 frames={n} us={n*33367} "
            f"ticks={n*16216200} hz=486000000 gaps50=2 gaps100=1 underruns=4",
            f"[timing] update={n} cpu={31000 if n > 490 else 21000} wall=33367 "
            "guest=33367 wait=0 drawable=100 compile=0 gpu=9500 draws=1046 builds=1",
        ])
    return case, "\n".join(lines)


class PerformanceTests(unittest.TestCase):
    def test_mounted_fire_checks_pressure_and_firing_independently_of_credit(self):
        case, log = fixture()
        case["input"] = "sustained-v1"
        perf.validate(case)
        log = log.replace("pad=7", "pad=4").replace("shots=1", "shots=0")
        lines = []
        for line in log.splitlines():
            if line.startswith("[scenario]"):
                n = int(line.split()[1].split("=")[1])
                line += f" mountedShot={int(n % 5 == 0)}"
                lines.append(f"[campaign] update={n} pressure=150")
            lines.append(line)
        log = "\n".join(lines)
        result = perf.measure(log, case)
        self.assertEqual(result["shots"], 0)
        self.assertEqual(result["mounted_fire_updates"], list(range(305, 501, 5)))
        other = dict(result, mounted_fire_updates=[310])
        self.assertIn("mounted firing sequence changed", perf.failures(result, other))
        with self.assertRaisesRegex(ValueError, "trigger"):
            perf.measure(log.replace("update=401 pressure=150", "update=401 pressure=0"), case)
        with self.assertRaisesRegex(ValueError, "confirmed shots"):
            perf.measure(log.replace("mountedShot=1", "mountedShot=0"), case)

    def test_private_immutable_import(self):
        case, _ = fixture()
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / "library"
            state = Path(tmp) / "local.sav"
            state.write_bytes(b"GR8E69" + bytes(26) + b"Dolphin" + bytes(1024))
            perf.register(folder, state, case)
            state.write_bytes(b"GR8E69" + bytes(1024))
            with self.assertRaises(ValueError):
                perf.register(folder, state, dict(case, name="bad"))
            with self.assertRaises(ValueError):
                perf.register(folder, state, dict(case, name="../escape"))
            entry, = perf.library(folder, [])
            self.assertEqual(entry["settings"], perf.SETTINGS)
            clone = folder / (entry["sha256"] + ".sav")
            with self.assertRaises(FileExistsError):
                perf.register(folder, clone, case)
            with self.assertRaises(ValueError):
                perf.library(folder, ["missing"])
            clone.write_bytes(b"changed")
            with self.assertRaises(ValueError):
                perf.library(folder, [])

    def test_tagged_state_requires_matching_disc_before_import(self):
        case, _ = fixture()
        with tempfile.TemporaryDirectory() as tmp:
            state = Path(tmp) / "quick.sav"
            data = b"GR8E69" + bytes(6) + b"RSD2" + bytes(16) + b"Dolphin" + bytes(1024)
            state.write_bytes(data)
            with self.assertRaisesRegex(ValueError, "disc"):
                perf.register(Path(tmp) / "library", state, case)
            entry = perf.register(Path(tmp) / "library", state, dict(case, disc=2, mission=9))
            self.assertEqual(entry["disc"], 2)

    def test_choose_window(self):
        case, log = fixture()
        self.assertEqual(perf.window(log, case), (320, 560))
        with self.assertRaises(ValueError):
            perf.window(log, dict(case, mission=3))
        with self.assertRaises(ValueError):
            perf.validate(dict(case, start=None))

    def test_exact_window(self):
        case, log = fixture()
        metrics = perf.measure(log, case)
        self.assertEqual(perf.failures(metrics), [])
        self.assertEqual((metrics["cpu_p95"], metrics["cpu_p99"]), (21, 31))
        self.assertEqual(metrics["cpu_mean"], 21.5)
        self.assertEqual((metrics["shots"], metrics["timer"], metrics["pad"]), (1, 400, 7))
        self.assertEqual((metrics["ammo_start"], metrics["ammo_end"]), (8, 7))
        self.assertEqual(metrics["builds"], 200)
        self.assertEqual(metrics["underruns"], 0)
        # A mounted or disabled weapon can consume the trigger without a scored shot.
        self.assertEqual(perf.measure(log.replace("shots=1", "shots=0"), case)["shots"], 0)

    def test_render_work_averages_include_intervals_without_completions(self):
        case, log = fixture()
        # Exclude the interval ending at the baseline. Two command buffers
        # completing together must count just once in the whole-window sum.
        for update, gpu, draws in [(300, 99999, 3000), (301, 0, 1000), (302, 19000, 1100)]:
            start = log.index(f"[timing] update={update} ")
            log = log[:start] + log[start:].replace(
                "gpu=9500 draws=1046", f"gpu={gpu} draws={draws}", 1)
        metrics = perf.measure(log, case)
        self.assertEqual(metrics["gpu_mean"], 9.5)
        self.assertEqual(metrics["draws_mean"], 1046.04)
        self.assertEqual(metrics["draws_max"], 1100)

    def test_performance_requires_both_budgets(self):
        case, log = fixture()
        fast = dict(case, settings=dict(perf.SETTINGS, budget=350))
        paired = log.replace("budget=1.50", "budget=3.50 gx=3.00")
        self.assertEqual(perf.measure(paired, fast), perf.measure(log, case))
        for bad in (log, paired.replace("budget=3.50 gx=3.00", "budget=2.25 gx=2.00"),
                    paired.replace(" gx=3.00", ""), paired.replace("gx=3.00", "gx=1.00"),
                    paired.replace("budget=3.50", "budget=1.50")):
            with self.assertRaises(ValueError):
                perf.measure(bad, fast)
        with self.assertRaises(ValueError):
            perf.measure(paired, case)

    def test_original_budget_control(self):
        case, log = fixture()
        original = dict(case, settings=dict(perf.SETTINGS, budget=100))
        with self.assertRaises(ValueError):
            perf.measure(log, original)
        metrics = perf.measure(log.replace("budget=1.50", "budget=1.00"), original)
        self.assertEqual(metrics["timer"], 400)

    def test_rejects_missing_or_wrong_evidence(self):
        case, log = fixture()
        for src, dest in (("pad=7", "pad=5"), ("level=11", "level=2"), ("map=1", "map=2"),
                          ("fov=100", "fov=110"), ("timer=800", "timer=0"),
                          ("[scenario] update=444", "missing"), ("[timing] update=444", "missing"),
                          ("width=1920", "width=1280"), ("samples=2", "samples=1")):
            with self.subTest(src=src), self.assertRaises(ValueError):
                perf.measure(log.replace(src, dest), case)
        with self.assertRaises(ValueError):
            perf.measure(log, dict(case, end=401))
        with self.assertRaises(ValueError):
            perf.validate(dict(case, disc=2))

    def test_same_endpoints_can_hide_changed_behavior(self):
        case, log = fixture()
        original = perf.measure(log, case)
        self.assertEqual(original["events"],
                         [[300, 0, 0, 8], [387, 7, 0, 8], [388, 7, 1, 7]])
        for old, new in (("shots=1 timer=776", "shots=0 timer=776"),
                         ("timer=774 ammo=8 pad=7", "timer=774 ammo=8 pad=0"),
                         ("timer=800 ammo=7", "timer=800 ammo=8")):
            with self.subTest(old=old):
                changed = perf.measure(log.replace(old, new), case)
                self.assertEqual(perf.failures(changed, original),
                                 ["input, shot or ammo sequence changed"])
        legacy = dict(original)
        del legacy["events"]
        self.assertFalse(perf.failures(original, legacy))
        self.assertTrue(perf.failures(legacy, original))

    def test_baselines_and_gates(self):
        case, log = fixture()
        metrics = perf.measure(log, case)
        baseline = dict(runs=[dict(case=case, metrics=metrics, repeat=1)])
        self.assertEqual(perf.reference(baseline, case, 1), metrics)
        for key, bad in (("sha256", "abc"), ("input", "neutral"), ("end", 600), ("settings", {})):
            with self.subTest(key=key), self.assertRaises(ValueError):
                perf.reference(baseline, dict(case, **{key: bad}), 1)
        with self.assertRaises(ValueError):
            perf.reference(baseline, case, 2)
        for key, bad in (("fps", 25), ("speed", .91), ("gaps100", 1), ("late_updates", 6),
                         ("underruns", 1), ("cpu_p95", 25), ("timer", 330), ("shots", 2),
                         ("ammo_end", 5)):
            with self.subTest(key=key):
                self.assertTrue(perf.failures(dict(metrics, **{key: bad}), metrics))
        self.assertFalse(perf.failures(dict(metrics, cpu_p95=21.4), metrics))
