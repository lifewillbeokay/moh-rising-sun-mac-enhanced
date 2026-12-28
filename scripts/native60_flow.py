#!/usr/bin/env python3
"""Replay or check pairs of muted campaign script traces at two update rates."""

import argparse
import json
from pathlib import Path
import tempfile

if __package__:
    from . import benchmark_native60 as bench
else:
    import benchmark_native60 as bench

perf = bench.perf
MISSING = (1 << 32) - 1
LIMITS = {"flow-walk": 900, "flow-sampan": 1000, "flow-carrier": 900, "flow-rescue": 480,
          "flow-bridge": 1900, "flow-death": 3600, "sweep": 2220}
MISSIONS = {"flow-sampan": 6, "flow-carrier": 9, "flow-rescue": 6,
            "flow-bridge": 5, "flow-death": 4, "sweep": 4}
# GR8E69 rev 0. Require these milestones in order. Independent actors, random
# chatter, and unrelated effect lifetimes can change between the two runs.
STEPS = {
    "flow-rescue": ((822, 1, 3), (820, 2, 4)),
    "flow-carrier": ((145, 2, 4),),
    "flow-sampan": ((760, 4, 8),),
    "flow-bridge": ((729, 2, 4), (134, 2, 3), (729, 4, 2), (221, 1, 3)),
    "sweep": ((336, 1, 3),),
}


WALK = {
    1: ((415, 1, 2), (434, 1, 3)),                  # Deck objective, gun prompt
    2: ((877, 1, 2), (1221, 1, 2), (155, 1, 2)),    # Boat spray, ambience, Oklahoma
    3: ((450, 4, 8), (446, 4, 8), (445, 4, 8)),     # Three aircraft
    4: ((264, 5, 7), (265, 5, 7), (28, 2, 12), (34, 1, 3), (35, 1, 3)),  # Raft, landing
    5: ((736, 1, 2), (737, 1, 2), *((i, 2, 4) for i in range(542, 547))),  # Swamp patrol
    7: ((6, 2, 4), (8, 2, 4)),                      # First infantry pair
    8: ((300, 1, 2), (114, 4, 8), (302, 1, 2), (115, 4, 8)),  # Two ambushes
}


def event_fields(events, steps):
    result = []
    stream = iter(events)
    for step in steps:
        for event in stream:
            if (event["trigger"], event["before"], event["after"]) == step:
                result.append(event["field"])
                break
        else:
            raise ValueError(f"Missing or out-of-order script step {step}")
    return result


def validate_route(mission, track):
    if not (mission in WALK if track == "flow-walk" else MISSIONS.get(track) == mission):
        raise ValueError("Wrong campaign mission for route")


def check(text, mission, track, native):
    validate_route(mission, track)
    if [s for s in text.splitlines() if s.startswith("[test-audio] ")] != ["[test-audio] muted=1"]:
        raise ValueError("Missing muted replay evidence")
    limit = LIMITS[track]
    # The screenshot taken on exit may add extra VI fields after the route.
    fields = bench.rows(text, "native-field")[:limit]
    flow = bench.rows(text, "native-flow")[:limit]
    for rows in (fields, flow):
        if [r["field"] for r in rows] != list(range(1, limit + 1)):
            raise ValueError("Missing or duplicated VI fields")
    events = [e for e in bench.rows(text, "native-event") if e["field"] <= limit]
    initial = {}
    state = {}
    changes = []
    previous = 0
    for event in events:
        i, trigger = event["field"], event["trigger"]
        if i < previous or i < 1 or not 0 <= trigger < flow[i - 1]["count"]:
            raise ValueError("Script event outside replay")
        if i == 1:
            initial[trigger] = event["after"]
        elif event["before"] != MISSING and event["after"] != MISSING:
            changes.append(event)
        if event["before"] != state.get(trigger, MISSING):
            raise ValueError("Discontinuous script state")
        state[trigger] = event["after"]
        previous = i
    if not initial:
        raise ValueError("No initial script state")
    steps = WALK[mission] if track == "flow-walk" else STEPS.get(track, ())
    markers = event_fields(changes, steps)
    death = next((r["field"] for r in flow if r["death"]), None)
    win = bench.check_handoff(fields, native) if track == "sweep" else None
    restart = None
    if track == "flow-death":
        if not death or death < 60:
            raise ValueError("Missing death in active encounter")
        start = fields[0]["update"]
        restart = next((r["field"] for r, f in zip(fields[death:], flow[death:])
                        if 0 < r["update"] < start and f["single"] and not f["death"]
                        and not f["letterbox"] and not f["exit"]), None)
        if not restart or restart + 60 > limit:
            raise ValueError("Missing playable restart after death")
        if not any(r["exit"] for r in flow[death:restart - 1]):
            raise ValueError("No level reload after death")
    elif death:
        raise ValueError("Unexpected death")
    if track == "flow-rescue":
        rescued = [r["rescued"] for r in flow]
        if set(rescued) != {0, 1} or rescued != sorted(rescued):
            raise ValueError("POW counter did not advance exactly once")
        count_field = rescued.index(1) + 1
        if not markers[0] <= count_field <= markers[1] or count_field + 60 > limit:
            raise ValueError("Unexpected POW counter timing")
        markers.insert(1, count_field)
    if win and not 0 <= win - markers[-1] <= 2:
        raise ValueError("Win disconnected from group death")
    for row, f in zip(fields, flow):
        i = row["field"]
        transitioning = death and death <= i < restart
        outro = bool(win and i >= win)
        if bool(row["won"]) != outro or (not transitioning and bool(f["exit"]) != outro):
            raise ValueError(f"Unexpected mission transition at {i}")
        if not (transitioning or outro):
            if not (f["map"] == 1 and f["level"] == perf.LEVELS[mission - 1]
                    and f["single"] and 0 < f["count"] <= 4096 and not f["death"]):
                raise ValueError(f"Unexpected mission state at {i}")
            if i > 1 and i != restart and row["update"] - fields[i - 2]["update"] not in (0, 1):
                raise ValueError(f"Discontinuous update at {i}")
        eligible = not (transitioning or outro or f["letterbox"])
        if row["native"] != int(native and eligible):
            raise ValueError(f"Wrong timing mode at {i}")
    stop = (win or death or (limit + 1)) - 1
    if native and (sum(r["native"] for r in fields[:stop]) < 60 or
                   restart and sum(r["native"] for r in fields[restart - 1:]) < 60):
        raise ValueError("Insufficient Native 60 gameplay")
    if fields[stop - 1]["update"] <= fields[0]["update"] or (
            restart and fields[-1]["update"] <= fields[restart - 1]["update"]):
        raise ValueError("No gameplay progress")
    return dict(initial=initial, start=fields[0]["update"], steps=markers,
                changes=changes, death=death, restart=restart, win=win)


def compare(control, native, mission, track):
    a, b = (check(text, mission, track, mode)
            for text, mode in ((control, False), (native, True)))
    if a["start"] != b["start"] or a["initial"] != b["initial"]:
        raise ValueError("Different checkpoint or initial script state")
    for result in (a, b):
        result.pop("initial")
        result["changes"] = len(result["changes"])
    return {"control": a, "native": b}


def replay(name, mission, track, binary):
    validate_route(mission, track)
    case, = perf.library(perf.LIBRARY, [name])
    if case["mission"] != mission:
        raise ValueError("Wrong registered checkpoint mission")
    root = Path(tempfile.mkdtemp(dir=perf.BUILD, prefix="native60-flow-"))
    print(f"Muted traces in {root}", flush=True)
    case = dict(case, input="neutral", start=4, end=LIMITS[track] + 4,
                settings=dict(perf.SETTINGS, scale=1, budget=perf.smoke.PERFORMANCE_CPU))
    logs = []
    for native in (False, True):
        directory = root / ("native" if native else "control")
        directory.mkdir()
        env = dict(RISING_SUN_EAGL="direct", RISING_SUN_PRESENTATION="0", RISING_SUN_TEST_MUTE="1",
                   RISING_SUN_CAMPAIGN_RATIO="2", RISING_SUN_CAMPAIGN_SEED="0", RISING_SUN_OFFSCREEN="1",
                   RISING_SUN_PERSISTENT_BODIES="1", RISING_SUN_NATIVE60=str(int(native)),
                   RISING_SUN_FIELD_REPLAY=track)
        log = perf.launch(case, directory, binary, perf.LIBRARY / (case["sha256"] + ".sav"),
                          extra_env=env)
        perf.smoke.check(log, directory.rglob("enhanced-gameplay*.png"))
        logs.append(log)
    return logs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mission", type=int, choices=range(1, 10))
    parser.add_argument("track", choices=LIMITS)
    parser.add_argument("logs", nargs="*", type=Path, help="Control and Native 60 boot logs")
    parser.add_argument("--checkpoint", help="Run both modes on a trusted registered state")
    parser.add_argument("--binary", type=Path, default=perf.BINARY)
    args = parser.parse_args()
    if len(args.logs) != (0 if args.checkpoint else 2):
        parser.error("Specify two boot logs or --checkpoint NAME")
    logs = (replay(args.checkpoint, args.mission, args.track, args.binary.resolve()) if args.checkpoint
            else [p.read_text(errors="replace") for p in args.logs])
    print(json.dumps(compare(*logs, args.mission, args.track), indent=2))


if __name__ == "__main__":
    main()
