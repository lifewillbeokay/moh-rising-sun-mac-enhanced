#!/usr/bin/env python3
"""Compare equal VI intervals on trusted, local Enhanced checkpoints."""

import argparse
import collections
import json
import math
import subprocess
import tempfile
from itertools import pairwise
from pathlib import Path

if __package__:
    from . import performance as perf
else:
    import performance as perf

TRACKS = ("action", "move", "fire", "burst", "jump", "idle", "sweep")
FIRST, LAST = 60, 420
FIELDS = LAST - FIRST
SECONDS = FIELDS * 1001 / 60000
rows = perf.rows


def interval(fields, native):
    sample = fields[FIRST - 1:LAST]
    if [r["field"] for r in sample] != list(range(FIRST, LAST + 1)):
        raise ValueError("Missing or repeated VI fields")
    if any(r["native"] != int(native) for r in sample):
        raise ValueError("Mode changed or ineligible checkpoint")
    first, last = sample[0], sample[-1]
    elapsed = (last["wall"] - first["wall"]) / 1e6
    if elapsed <= 0 or any(b["update"] - a["update"] not in (0, 1) or b["wall"] <= a["wall"]
                           for a, b in pairwise(sample)):
        raise ValueError("Invalid clock or discontinuous game updates")
    if not first["update"] < last["update"]:
        raise ValueError("No game progress")
    return dict(start=first["update"], end=last["update"]), elapsed


def commands(track: str, field: int) -> tuple[int, int, int, bool, bool]:
    # Signs of the clamped left X, left Y and right X axes, jump and fire.
    if track == "sweep":
        return 0, 0, -1 if (field + 38) // 76 % 2 else 1, False, True
    if not FIRST <= field < LAST:
        return 0, 0, 0, False, False
    if track == "jump":
        return int(76 <= field < 150), 0, 0, 80 <= field < 90, False
    if track in ("action", "move"):
        return 0, int(field < 120), int(158 <= field < 218), False, track == "action" and 240 <= field < 360
    return 0, 0, 0, False, track == "fire" or (track == "burst" and field % 24 < 12)


def axis(value: int) -> int:
    byte = value & 255
    return -1 if byte >= 128 else int(byte > 0)


def check_controls(fields, actors, track):
    by_update = {r["update"]: r for r in actors}
    for row in fields[FIRST:LAST]:
        pad = by_update[row["update"]]
        sticks = pad["sticks"]
        x, y, look = (axis(sticks >> shift) for shift in (24, 16, 8))
        actual = x, y, look, bool(pad["buttons"] & 0x800), bool(pad["pressure"] & 255)
        # Polling can land on either side of a two-field update boundary.
        field = row["field"] - 1
        if actual not in (commands(track, field + offset) for offset in (0, -1, 1, -2, 2)):
            raise ValueError(f"Wrong input at field {field}")


def check_handoff(fields, native):
    if not fields or fields[0]["won"] or not any(r["native"] == int(native) for r in fields):
        raise ValueError("Expected an active encounter before the win")
    win = next((i for i, r in enumerate(fields) if r["won"]), None)
    if win is None or win < LAST or len(fields) < win + 60:
        raise ValueError("No sustained mission transition after the benchmark interval")
    if any(r["field"] != i + 1 or r["native"] != int(native)
           for i, r in enumerate(fields[:win])):
        raise ValueError("Missing fields or timing change during the fight")
    post = fields[win:win + 60]
    if any(r["field"] != win + i + 1 or not r["won"] for i, r in enumerate(post)):
        raise ValueError("Missing or transient win")
    if any(r["native"] for r in post):
        raise ValueError("Native timing continued into the mission outro")
    return fields[win]["field"]


def presentation(text, start, end):
    # Presentation callbacks can arrive out of order. Sort by display time
    # and retain the update IDs so a missing timestamp cannot look like a
    # slow adjacent frame. Still report all gaps and fail incomplete runs.
    reports = [r for r in rows(text, "shown") if start < r["update"] <= end]
    displayed = sorted((r["us"], r["update"]) for r in reports if r["us"] > 0 and not r["middle"])
    times = sorted({t for t, _ in displayed})
    count = end - start
    complete = (len(reports) == len(times) == count and
                [i for _, i in displayed] == list(range(start + 1, end + 1)))
    gaps = [b - a for a, b in pairwise(times)]
    adjacent = [b - a for (a, i), (b, j) in pairwise(displayed) if j == i + 1 and b > a]
    # This is a compositor interval only. It omits input handling,
    # simulation and the scene passes before submitScreen.
    offers = [r for r in rows(text, "native-offer") if start < r["update"] <= end]
    unique = collections.Counter(r["update"] for r in offers)
    offered = {r["update"]: r["us"] for r in offers if unique[r["update"]] == 1}
    paced = sum(r.get("paced") == 1 for r in offers if unique[r["update"]] == 1)
    latency = [t - offered[i] for t, i in displayed if 0 < offered.get(i, 0) <= t]

    def ms(values, quantile):
        return sorted(values)[math.ceil(quantile * len(values)) - 1] / 1000 if values else None

    return dict(shown=len(times), complete=complete, offers=len(offered), paced=paced,
                unpaced=len(offered) - paced,
                display_fps=round(1e6 * len(gaps) / sum(gaps), 2) if gaps else None,
                gaps25=sum(g > 25000 for g in gaps), adjacent=len(adjacent),
                adjacent_gaps25=sum(g > 25000 for g in adjacent), interval_p95_ms=ms(adjacent, .95),
                submit_samples=len(latency), submit_p50_ms=ms(latency, .50), submit_p95_ms=ms(latency, .95))


def pacing_issues(trial):
    # Opt in on a 60 Hz screen. Controls and higher refresh rates use the
    # normal presentation path. Allow a few startup frames during recovery.
    count = trial["real_frames"]
    issues = []
    if trial["offers"] != count or trial["submit_samples"] != count:
        issues.append("incomplete submission timing")
    if trial["paced"] < .95 * count:
        issues.append("insufficient paced frames")
    if (trial["display_fps"] or 0) < 58 or (trial["interval_p95_ms"] or math.inf) > 20:
        issues.append("display pacing")
    return issues


def measure(text, mission, track, native, scale):
    if "[test-audio] muted=1" not in text:
        raise ValueError("Expected a muted test")
    fields = rows(text, "native-field")
    window, elapsed = interval(fields, native)
    start, end = window["start"], window["end"]
    count = end - start
    game = perf.records(text, "scenario", window)
    actors = perf.records(text, "campaign", window)
    if any(r["level"] != perf.LEVELS[mission - 1] or r["map"] != 1 or r["fov"] != 100 for r in game):
        raise ValueError("Unexpected mission or field of view")
    if any(r["ratio"] != 2 or not r["valid"] for r in actors):
        raise ValueError("Invalid scene or aspect ratio")
    check_controls(fields, actors, track)
    frames = perf.records(text, "eagl-frame", window)
    renders = perf.records(text, "eagl-play", window)
    if any(r["views"] or r["errors"] or r["packet_errors"] for r in renders):
        raise ValueError("Renderer errors or interpolated views")
    if len({r["serial"] for r in frames}) != count + 1:
        raise ValueError("Repeated frame submissions")
    widths = collections.Counter()
    if native:
        for row in perf.records(text, "eagl-raster", window)[1:]:
            if row["samples"] != 2 or not 640 <= row["width"] <= 640 * scale:
                raise ValueError("Unexpected MSAA or raster size")
            widths[row["width"]] += 1
    cpu = sorted(r["cpu"] for r in perf.records(text, "timing", window))
    # Record the turn before the first shot. Recoil draws random yaw
    # offsets, so the final angle alone cannot diagnose stick sensitivity.
    aimed = next((a for a in actors if a["update"] == fields[233]["update"]), None)
    t = game[-1]["timer"] - game[0]["timer"]
    def pos(r):
        return tuple(r[k] / 1000 for k in ("x", "y", "z"))

    # A moving platform travels during the extra field between consecutive
    # 30 Hz samples. Keep the immediately preceding pose for clock alignment.
    before = next((r for r in rows(text, "campaign") if r["update"] == start - 1), None)
    timer = next((r["timer"] for r in rows(text, "scenario") if r["update"] == start - 1), None)
    previous: dict[str, tuple[float, ...]] = {}
    if before and before["valid"] and timer == game[0]["timer"] - 1:
        previous["start"] = pos(before)
    if game[-2]["timer"] == game[-1]["timer"] - 1:
        previous["end"] = pos(actors[-2])
    win_field = check_handoff(fields, native) if track == "sweep" else None
    return dict(win_field=win_field, updates=count, real_frames=len(frames) - 1, fps=round(count / elapsed, 2),
                speed=round(SECONDS / elapsed, 4), cpu_p95_ms=cpu[math.ceil(.95 * count) - 1] / 1000,
                **presentation(text, start, end), widths=dict(widths), fields=t,
                shots=game[-1]["shots"] - game[0]["shots"], ammo=game[-1]["ammo"],
                mounted=sum(r["mountedShot"] for r in game[1:]),
                won=fields[LAST - 1]["won"], previous=previous,
                clocks={"start": game[0]["timer"], "end": game[-1]["timer"]},
                start=pos(actors[0]), end=pos(actors[-1]),
                yaw=actors[-1]["yaw"], pitch=actors[-1]["pitch"],
                aim_yaw=aimed["yaw"] if aimed and track in ("move", "action") else None,
                aim_pitch=aimed["pitch"] if aimed and track in ("move", "action") else None,
                living=actors[-1]["living"], friendly=actors[-1]["friendly"])


def compare(a, b):
    changes = [key for key in ("shots", "ammo", "mounted", "won", "living", "friendly")
               if a[key] != b[key]]
    if a["win_field"] and b["win_field"] and abs(a["win_field"] - b["win_field"]) > 2:
        changes.append("win timing")
    if any(abs(run["fields"] - FIELDS) > 2 for run in (a, b)):
        changes.append("timer")
    for key in ("start", "end"):
        early, late = sorted((a, b), key=lambda r: r["clocks"][key])
        distance = math.dist(a[key], b[key])
        if late["clocks"][key] - early["clocks"][key] == 1 and key in late["previous"]:
            distance = math.dist(early[key], late["previous"][key])
        if distance > .05:
            changes.append(key)
    for key in ("aim_yaw", "aim_pitch", "yaw", "pitch"):
        if a[key] is None and b[key] is None:
            continue
        if a[key] is None or b[key] is None or abs(math.remainder((a[key] - b[key]) / 1000, math.tau)) > math.radians(1):
            changes.append(key)
    return changes


def field_log(case: perf.Checkpoint, track: str, native: bool, binary: Path, folder: Path, *,
              onscreen: bool = False, **options: str) -> str:
    """Use the same muted input and renderer for timing and mission flow checks."""
    folder.mkdir()
    env = dict(RISING_SUN_EAGL="direct", RISING_SUN_PRESENTATION="0", RISING_SUN_TEST_MUTE="1",
               RISING_SUN_CAMPAIGN_RATIO="2", RISING_SUN_CAMPAIGN_SEED="0",
               RISING_SUN_PERSISTENT_BODIES="1", RISING_SUN_NATIVE60=str(int(native)),
               RISING_SUN_FIELD_REPLAY=track, **options)
    if not onscreen:
        env["RISING_SUN_OFFSCREEN"] = "1"
    text = perf.launch(case, folder, binary, perf.LIBRARY / (case["sha256"] + ".sav"), extra_env=env)
    perf.smoke.check(text, folder.rglob("enhanced-gameplay*.png"))
    return text


def replay(case: perf.Checkpoint, track: str, native: bool, scale: int, binary: Path, folder: Path, onscreen: bool):
    case = {**case, "input": "neutral", "start": FIRST, "end": LAST + 1,
            "settings": dict(perf.SETTINGS, scale=scale, budget=perf.smoke.PERFORMANCE_CPU)}
    text = field_log(case, track, native, binary, folder, onscreen=onscreen, RISING_SUN_FILTER_TEST="4")
    return measure(text, case["mission"], track, native, scale)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*")
    parser.add_argument("--track", choices=TRACKS)
    parser.add_argument("--binary", type=Path, default=perf.BINARY)
    parser.add_argument("--scale", type=int, choices=range(1, 5), default=4)
    parser.add_argument("--onscreen", action="store_true")
    parser.add_argument("--require-paced", action="store_true",
                        help="Check Native 60 display cadence and queue coverage on a visible 60 Hz screen")
    args = parser.parse_args()
    if args.require_paced and not args.onscreen:
        parser.error("--require-paced needs --onscreen")
    cases = sorted(perf.library(perf.LIBRARY, args.names), key=lambda c: c["mission"])
    directory = Path(tempfile.mkdtemp(dir=perf.BUILD, prefix="native60-"))
    print(f"Muted comparisons in {directory}", flush=True)
    binary_id = perf.digest(args.binary)
    failed = False
    for index, case in enumerate(cases):
        track = args.track or ("fire" if case["mission"] == 2 or case["input"] == "sustained-v1" else "action")
        issues: list[str] = []
        results = {}
        for native in ((True, False) if index % 2 else (False, True)):
            variant = "native" if native else "control"
            folder = directory / (case["name"] + "-" + variant)
            try:
                results[variant] = replay(case, track, native, args.scale, args.binary.resolve(), folder, args.onscreen)
            except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
                issues.append(f"{variant} failed: {error}")
        if not issues:
            control, trial = results["control"], results["native"]
            issues.extend(compare(control, trial))
            if trial["fps"] < 58 or not .98 <= trial["speed"] <= 1.02:
                issues.append("performance")
            if args.onscreen and any(not r["complete"] for r in (control, trial)):
                issues.append("incomplete display timestamps")
            if args.require_paced:
                issues.extend(pacing_issues(trial))
        failed |= bool(issues)
        result = dict(name=case["name"], track=track, scale=args.scale, binary_sha256=binary_id,
                      checkpoint_sha256=case["sha256"], onscreen=args.onscreen, review=issues, **results)
        (directory / (case["name"] + ".json")).write_text(json.dumps(result, indent=2) + "\n")
        rates = [results.get(v, {}).get("fps", "failed") for v in ("control", "native")]
        print(case["name"], track, rates[0], "->", rates[1], issues, flush=True)
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
