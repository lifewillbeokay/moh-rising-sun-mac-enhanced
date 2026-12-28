"""Offline campaign progression regressions without game data."""

from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

from scripts import native60_flow as flow


def trace(track, native, steps, *, mission=None, death=500, restart=900):
    mission = mission or flow.MISSIONS[track]
    lines = ["[test-audio] muted=1"]
    initial = {}
    for _, trigger, before, _ in steps:
        initial.setdefault(trigger, before)
    for trigger, value in initial.items():
        lines.append(f"[native-event] field=1 trigger={trigger} before={flow.MISSING} after={value}")
    for i, trigger, before, after in steps:
        lines.append(f"[native-event] field={i} trigger={trigger} before={before} after={after}")
    for i in range(1, flow.LIMITS[track] + 1):
        dead = track == "flow-death" and death <= i < restart
        win = int(track == "sweep" and i >= 800)
        active = int(native and not dead and not win)
        start = 10000 if track != "flow-death" or i < restart else -restart + 2
        update = start + i - 1 if active else (start + i) // 2 + 5000
        rescued = int(track == "flow-rescue" and i >= 350)
        leaving = int(win or (dead and i >= death + 180))
        lines.append(f"[native-field] field={i} update={update} native={active} won={win}")
        lines.append(f"[native-flow] field={i} map=1 level={flow.perf.LEVELS[mission - 1]} "
                     f"single=1 death={int(dead and not leaving)} exit={leaving} letterbox=0 rescued={rescued} count=1000")
    return "\n".join(lines)


class Native60FlowTests(unittest.TestCase):
    def test_read_only_probe_and_controller_routes(self):
        with tempfile.TemporaryDirectory() as directory:
            exe = Path(directory) / "flow"
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            Path(__file__).with_name("native60_flow.cpp"), "-o", exe], check=True)
            result = subprocess.run([exe], check=True, stderr=subprocess.PIPE, text=True)
        self.assertEqual([e["field"] for e in flow.bench.rows(result.stderr, "native-flow")], [1, 2, 3])
        self.assertEqual(flow.bench.rows(result.stderr, "native-event"), [
            dict(field=1, trigger=471, before=flow.MISSING, after=2),
            dict(field=3, trigger=471, before=2, after=4)])

    def test_bridge_needs_charge_objective_and_doorway(self):
        steps = [(784, 729, 2, 4), (1210, 134, 2, 3), (1212, 729, 4, 2), (1744, 221, 1, 3)]
        control = trace("flow-bridge", False, steps)
        native = trace("flow-bridge", True, [(780, 729, 2, 4), (1202, 134, 2, 3),
                                             (1203, 729, 4, 2), (1715, 221, 1, 3)])
        result = flow.compare(control, native, 5, "flow-bridge")
        self.assertEqual(result["native"]["steps"], [780, 1202, 1203, 1715])
        with self.assertRaisesRegex(ValueError, "script step"):
            flow.check(trace("flow-bridge", True, steps[:-1]), 5, "flow-bridge", True)
        with self.assertRaisesRegex(ValueError, "script step"):
            flow.check(trace("flow-bridge", True, [(100, 600, 1, 2)]), 5, "flow-bridge", True)

    def test_rescue_requires_durable_counter_and_same_mission(self):
        log = trace("flow-rescue", True, [(217, 822, 1, 3), (351, 820, 2, 4)])
        self.assertEqual(flow.check(log, 6, "flow-rescue", True)["steps"], [217, 350, 351])
        for broken in (log.replace("rescued=1", "rescued=0"), log.replace("level=5", "level=4", 1),
                       log.replace("muted=1", "muted=0"), log.replace("native=1", "native=0", 1),
                       log.replace("field=400 ", "field=399 ", 1),
                       log.replace("before=2 after=4", "before=3 after=4")):
            with self.assertRaises(ValueError):
                flow.check(broken, 6, "flow-rescue", True)

    def test_campaign_routes_and_trigger_identity(self):
        self.assertEqual(set(flow.WALK) | set(flow.MISSIONS.values()), set(range(1, 10)))
        for mission, track, event in [(6, "flow-sampan", (918, 760, 4, 8)),
                                      (9, "flow-carrier", (189, 145, 2, 4))]:
            control = trace(track, False, [event])
            native = trace(track, True, [event])
            self.assertEqual(flow.compare(control, native, mission, track)["native"]["steps"], [event[0]])
            with self.assertRaisesRegex(ValueError, "Different checkpoint"):
                flow.compare(control, native.replace("update=10000", "update=10001", 1), mission, track)
            with self.assertRaisesRegex(ValueError, "Wrong campaign"):
                flow.check(native, 3, track, True)

    def test_runner_is_muted_offscreen_and_validates_mission(self):
        case = dict(name="deck", mission=1, sha256="a" * 64)
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(flow.perf, "BUILD", Path(folder)), \
             mock.patch.object(flow.perf, "library", return_value=[case]), \
             mock.patch.object(flow.perf, "launch", side_effect=["control", "native"]) as launch, \
             mock.patch.object(flow.perf.smoke, "check"):
            with self.assertRaises(ValueError):
                flow.replay("deck", 6, "flow-rescue", "binary")
            launch.assert_not_called()
            self.assertEqual(flow.replay("deck", 1, "flow-walk", "binary"), ["control", "native"])
            for i, call in enumerate(launch.call_args_list):
                env = call.kwargs["extra_env"]
                self.assertEqual(env["RISING_SUN_NATIVE60"], str(i))
                self.assertEqual(env["RISING_SUN_TEST_MUTE"], "1")
                self.assertEqual(env["RISING_SUN_OFFSCREEN"], "1")
                self.assertEqual(env["RISING_SUN_FIELD_REPLAY"], "flow-walk")

    def test_ordered_ambushes_and_missing_second_lid(self):
        steps = [(185, 300, 1, 2), (258, 114, 4, 8), (489, 302, 1, 2), (501, 115, 4, 8)]
        log = trace("flow-walk", True, steps, mission=8)
        self.assertEqual(flow.check(log, 8, "flow-walk", True)["steps"], [185, 258, 489, 501])
        with self.assertRaisesRegex(ValueError, "script step"):
            flow.check(trace("flow-walk", True, steps[:-1], mission=8), 8, "flow-walk", True)

    def test_victory_and_outro(self):
        log = trace("sweep", True, [(799, 336, 1, 3)])
        self.assertEqual(flow.check(log, 4, "sweep", True)["win"], 800)
        for broken in (log.replace("won=1", "won=0"),
                       log.replace("native=0 won=1", "native=1 won=1", 1),
                       log.replace("exit=1", "exit=0", 1),
                       log.replace("field=799 trigger", "field=700 trigger")):
            with self.assertRaises(ValueError):
                flow.check(broken, 4, "sweep", True)

    def test_death_requires_new_gameplay_in_same_level(self):
        steps = [(120, 303, 1, 4)]
        log = trace("flow-death", True, steps)
        result = flow.check(log, 4, "flow-death", True)
        self.assertEqual((result["death"], result["restart"]), (500, 900))
        for broken in (trace("flow-death", True, steps, restart=3600),
                       log.replace("native=0", "native=1", 1),
                       log.replace("death=1", "death=0"),
                       log.replace("exit=1", "exit=0"),
                       log.replace("field=680 update=10340 native=0", "field=680 update=10340 native=1")):
            with self.assertRaises(ValueError):
                flow.check(broken, 4, "flow-death", True)


if __name__ == "__main__":
    unittest.main()
