#!/usr/bin/env python3
"""Run isolated Enhanced checkpoints. All states and reports stay under .build."""

import argparse
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import tempfile
from itertools import pairwise
from pathlib import Path
from typing import TypedDict

if __package__:
    from . import smoke
else:
    import smoke

BUILD = smoke.ROOT / ".build"
LIBRARY = BUILD / "checkpoints"
BINARY = BUILD / "Rising Sun Enhanced.app/Contents/MacOS/RisingSun"
SETTINGS = dict(scale=3, ratio=2, samples=2, fov=100, budget=150)
# US front end s_nextLevel order. A campaign slot is not a level number.
LEVELS = (1, 11, 2, 3, 4, 5, 7, 8, 9)
MISSIONS = (
    "Day of Infamy", "Pearl Harbor", "Fall of the Philippines",
    "Midnight Raid on Guadalcanal", "Pistol Pete Showdown", "Singapore Sling",
    "In Search of Yamashita's Gold", "A Bridge on the River Kwai",
    "Supercarrier Sabotage",
)


class Window(TypedDict):
    start: int
    end: int


class Checkpoint(Window):
    name: str
    mission: int
    disc: int
    input: str
    settings: dict[str, int]
    sha256: str


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def validate(case, discover=False):
    if not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,47}", case["name"]):
        raise ValueError("Use a lowercase checkpoint name with letters, digits, - or _")
    if not 1 <= case["mission"] <= len(MISSIONS):
        raise ValueError("Invalid campaign position")
    if not discover and not (isinstance(case["start"], int) and isinstance(case["end"], int)
                             and 4 <= case["start"] < case["end"] < 1000000
                             and case["end"] - case["start"] >= 150):
        raise ValueError("Provide both endpoints (minimum 150 updates), or omit both")
    if case["disc"] != (2 if case["mission"] >= 7 else 1):
        raise ValueError("Use Disc 1 for missions 1–6 and Disc 2 for 7–9")
    if case["input"] not in ("neutral", "action-v1", "sustained-v1"):
        raise ValueError("Unknown input script")


def register(folder, state, case):
    discover = case["start"] is None and case["end"] is None
    validate(case, discover)
    with state.open("rb") as f:
        header = f.read(47)
    if header[:6] != b"GR8E69" or header[32:39] != b"Dolphin" or state.stat().st_size < 1024:
        raise ValueError("Expected a trusted local GR8E69 runtime state, not a card file")
    if header[12:15] == b"RSD" and header[15:16] != str(case["disc"]).encode():
        raise ValueError("Checkpoint disc does not match the requested disc")
    folder.mkdir(parents=True, exist_ok=True)
    record = folder / (case["name"] + ".json")
    if record.exists():
        raise FileExistsError(f"Checkpoint {case['name']} already exists")
    hashed = digest(state)
    copy = folder / (hashed + ".sav")
    if not copy.exists():
        with copy.open("xb") as f, state.open("rb") as source:
            shutil.copyfileobj(source, f)
    if digest(copy) != hashed:
        raise ValueError("State changed during import or stored copy is damaged")
    case = {**case, "sha256": hashed, "settings": SETTINGS}
    if discover:
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            log = launch(case, Path(tmp), BINARY, copy, discover=True)
        case["start"], case["end"] = window(log, case)
        validate(case)
    with record.open("x") as f:
        json.dump(case, f, indent=2)
    return case


def library(folder: Path, names) -> list[Checkpoint]:
    cases = []
    for path in sorted(folder.glob("*.json")):
        case = json.loads(path.read_text())
        validate(case)
        if path.stem != case["name"] or case["settings"] != SETTINGS:
            raise ValueError(f"Unexpected manifest name or settings in {path}")
        if names and case["name"] not in names:
            continue
        key = case["sha256"]
        if not re.fullmatch("[0-9a-f]{64}", key) or digest(folder / (key + ".sav")) != key:
            raise ValueError(f"Changed checkpoint for {path.stem}")
        cases.append(case)
    if not cases or set(names) - {c["name"] for c in cases}:
        raise ValueError("No matching checkpoints. Register each trusted state with add first")
    return cases


def rows(log: str, tag: str) -> list[dict[str, int]]:
    """Extract signed counters from the tagged telemetry stream."""
    return [{k: int(v) for k, v in re.findall(r"(\w+)=(-?\d+)\b", line)}
            for line in log.splitlines() if line.startswith(f"[{tag}] ")]


def records(log: str, tag: str, case) -> list[dict[str, int]]:
    # A timing sample describes the interval ending at this update. Other
    # counters include the baseline itself.
    first = case["start"] + (tag == "timing")
    selected = [r for r in rows(log, tag) if first <= r["update"] <= case["end"]]
    if [r["update"] for r in selected] != list(range(first, case["end"] + 1)):
        raise ValueError(f"Missing or discontinuous {tag} evidence")
    return selected


def check_fire(game, actors):
    # The regular action bitmask is cumulative. Check actual clamped port 1
    # pressure on every update after allowing two ticks for the first poll.
    if any(not (s["pressure"] & 255) for s in actors[2:]):
        raise ValueError("Right trigger released during sustained fire")
    # The accuracy tally excludes mounted guns. Their weapon update sets a
    # separate fired bit, cleared on the next update. Reject a dry trigger.
    split = len(game) // 2
    for part in (game[:split + 1], game[split:]):
        if (part[-1]["pad"] != 4 or
                (part[-1]["shots"] <= part[0]["shots"] and not any(r["mountedShot"] for r in part[1:]))):
            raise ValueError("No confirmed shots in both halves of sustained fire")


def measure(log, case):
    settings = case.get("settings", SETTINGS)
    deck = smoke.measure_deck(log, settings["scale"], wide_samples=settings["samples"],
                              original_budget=settings["budget"] == 100,
                              performance=settings["budget"] == smoke.PERFORMANCE_CPU,
                              window=(case["start"], case["end"]))
    values: dict[str, float] = {}
    game, frames = (records(log, tag, case) for tag in ("scenario", "timing"))
    for row in game:
        if (row["fov"] != settings["fov"] or row["map"] != 1
                or row["level"] != LEVELS[case["mission"] - 1]):
            raise ValueError(f"Unexpected mission or field of view at {row['update']} "
                             f"(map {row['map']}, level {row['level']}, FOV {row['fov']})")
    if case["input"] == "action-v1" and game[-1]["pad"] != 7:
        raise ValueError("Missing movement, aim or trigger at the game's PADStatus")
    mounted = {}
    if case["input"] == "sustained-v1":
        check_fire(game, records(log, "campaign", case))
        mounted["mounted_fire_updates"] = [row["update"] for row in game[1:] if row["mountedShot"]]
    for name in ("cpu", "wall", "guest", "wait", "drawable", "compile", "gpu"):
        times = sorted(r[name] for r in frames)
        values[f"{name}_mean"] = sum(times) / len(times) / 1000
        for p in (50, 95, 99):
            values[f"{name}_p{p}"] = times[math.ceil(len(times) * p / 100) - 1] / 1000
    if any(b["timer"] < a["timer"] or b["shots"] < a["shots"] for a, b in pairwise(game)):
        raise ValueError("Live statistics reset during replay")
    # A delayed shot or a transient clip change can leave both endpoints
    # unchanged. Keep a sparse trace keyed to logical updates, not wall time.
    events = []
    previous = None
    for row in game:
        state = (row["pad"], row["shots"] - game[0]["shots"], row["ammo"])
        if state != previous:
            events.append([row["update"], *state])
            previous = state
    return dict(**deck, **values, **mounted, events=events,
                builds=sum(r["builds"] for r in frames),
                draws_mean=sum(r["draws"] for r in frames) / len(frames),
                draws_max=max(r["draws"] for r in frames),
                ammo_start=game[0]["ammo"], ammo_end=game[-1]["ammo"],
                shots=game[-1]["shots"] - game[0]["shots"],
                timer=game[-1]["timer"] - game[0]["timer"], pad=game[-1]["pad"])


def failures(metrics, baseline=None):
    errors = []
    if not 0.99 <= metrics["speed"] <= 1.01:
        errors.append("clock outside 99–101%")
    if metrics["underruns"] != 0:
        errors.append("audio underruns")
    try:
        smoke.require_pacing(metrics)
    except ValueError as error:
        errors.append(str(error))
    if baseline:
        # Allow measurement noise. Flag changes in gameplay as well as timing.
        if metrics["cpu_p95"] > max(baseline["cpu_p95"] * 1.10, baseline["cpu_p95"] + 1):
            errors.append("p95 CPU regression")
        if (any(metrics[k] != baseline[k] for k in ("shots", "ammo_start", "ammo_end"))
                or abs(metrics["timer"] - baseline["timer"]) > 1):
            errors.append("shots, ammo or level timer changed")
        if "events" in baseline and metrics.get("events") != baseline["events"]:
            errors.append("input, shot or ammo sequence changed")
        if metrics.get("mounted_fire_updates") != baseline.get("mounted_fire_updates"):
            errors.append("mounted firing sequence changed")
    return errors


def reference(report, case, repeat):
    if report is None:
        return None
    matches = [r for r in report["runs"] if r["case"] == case and r["repeat"] == repeat]
    if len(matches) != 1 or not matches[0].get("metrics"):
        raise ValueError("No matching state, window, input, settings and repetition in baseline")
    return matches[0]["metrics"]


def window(log, case):
    first = re.search(r"^\[scenario\] update=(\d+) map=(\d+) level=(\d+) ", log, re.M)
    if not first or int(first[2]) != 1 or int(first[3]) != LEVELS[case["mission"] - 1]:
        raise ValueError("Could not confirm the expected mission in this state")
    update = int(first[1])
    return update + 60, update + 300


def launch(case, directory, binary, state, discover=False, *, on_start=None, extra_env=None):
    env = {k: v for k, v in os.environ.items() if not k.startswith("RISING_SUN_")}
    if extra_env:
        allowed = {"RISING_SUN_CAMPAIGN_RATIO", "RISING_SUN_CAMPAIGN_SEED",
                   "RISING_SUN_NO_BATCH_OPT", "RISING_SUN_NO_DISPATCH_OPT",
                   "RISING_SUN_NO_NATIVE_OPT", "RISING_SUN_BATCH_STATS", "RISING_SUN_PRESENTATION",
                   "RISING_SUN_NO_NATIVE_ENGINE", "RISING_SUN_ENGINE_STATS",
                   "RISING_SUN_NO_NATIVE_RENDERER", "RISING_SUN_NO_NATIVE_GEOMETRY",
                   "RISING_SUN_NO_NATIVE_MATERIALS", "RISING_SUN_NO_NATIVE_SKINNING",
                   "RISING_SUN_EAGL", "RISING_SUN_EAGL_STREAM", "RISING_SUN_EAGL_UNTIL",
                   "RISING_SUN_EAGL_PROFILE_PAIRS", "RISING_SUN_EAGL_SAVE_TEST",
                   "RISING_SUN_LOOK_TEST", "RISING_SUN_NO_FRESH_LOOK", "RISING_SUN_LOOK_PROFILE",
                   "RISING_SUN_CAPTURE_UPDATE", "RISING_SUN_OFFSCREEN", "RISING_SUN_LAYOUT_TEST",
                   "RISING_SUN_MOTION_REPORT", "RISING_SUN_MATERIAL_STATS", "RISING_SUN_SKIN_STATS",
                   "RISING_SUN_SPATIAL_TEST", "RISING_SUN_FILTER_TEST", "RISING_SUN_TEST_MUTE", "RISING_SUN_PERSISTENT_BODIES",
                   "RISING_SUN_SHORT_QUEUE", "RISING_SUN_NATIVE60", "RISING_SUN_FIELD_REPLAY"}
        if set(extra_env) - allowed:
            raise ValueError("Unexpected benchmark switches")
        env.update(extra_env)
    env.update(STATICRECOMP_DISPATCH_SAMPLES="1", RISING_SUN_BENCH="1", RISING_SUN_PROFILE="1",
               RISING_SUN_SCALE=str(case["settings"].get("scale", SETTINGS["scale"])), RISING_SUN_DECK_STATE=str(state),
               RISING_SUN_TEST_DIR=str(directory), RISING_SUN_PROFILE_END="1" if discover else str(case["end"] + 3))
    if not discover and case["input"] in ("action-v1", "sustained-v1"):
        env["RISING_SUN_ACTION_START"] = str(case["start"])
        if case["input"] == "sustained-v1":
            env["RISING_SUN_HOLD_FIRE"] = "1"
    if case["settings"]["budget"] == 100:
        env["RISING_SUN_ORIGINAL_BUDGET"] = "1"
    elif case["settings"]["budget"] == smoke.PERFORMANCE_CPU:
        env["RISING_SUN_PERFORMANCE"] = "1"
    if case["disc"] == 2:
        env["RISING_SUN_SECOND_DISC"] = "1"
    discs = json.loads((BUILD / "discs.json").read_text())
    if len(discs) < case["disc"]:
        raise ValueError("Missing required disc")
    seconds = 22 if discover else 19 + math.ceil((case["end"] - case["start"]) / 27)
    # The CPU exits at PROFILE_END. Isolated comparisons also decode the
    # reference, wait on GPU readback and write images. Give the watchdog
    # more time without shortening the measured update window.
    # A longer muted stress replay may also run below real time.
    # Keep the same required update range on both sides of a comparison.
    if not discover and ("RISING_SUN_CAPTURE_UPDATE" in env or env.get("RISING_SUN_TEST_MUTE") == "1"):
        seconds += 60
    log = directory / "boot.log"
    with log.open("w") as out:
        command = [binary, "--smoke", str(seconds), *discs]
        with subprocess.Popen(command, env=env, stdout=out, stderr=subprocess.STDOUT) as process:
            try:
                if on_start:
                    on_start(process, directory, case)
                if process.wait(timeout=seconds + 60):
                    raise subprocess.CalledProcessError(process.returncode, command)
            except BaseException:
                if process.poll() is None:
                    process.kill()
                raise
    return log.read_text(errors="replace")


def replay(case, directory, binary):
    directory.mkdir()
    text = launch(case, directory, binary, LIBRARY / (case["sha256"] + ".sav"))
    smoke.check(text, directory.rglob("enhanced-gameplay*.png"))
    return measure(text, case)


def run(args, cases):
    baseline = json.loads(args.compare.read_text()) if args.compare else None
    root = Path(tempfile.mkdtemp(prefix="perf-", dir=BUILD))
    runs = []
    report = dict(binary_sha256=digest(args.binary), runs=runs)
    output = root / "report.json"
    print("Report", output, flush=True)
    for repeat in range(1, args.repeat + 1):
        for case in cases:
            name = case["name"]
            result = {"case": case, "repeat": repeat}
            runs.append(result)
            try:
                before = reference(baseline, case, repeat)
                m = replay(case, root / f"{name}-{repeat}", args.binary)
                cpu_p95 = m["cpu_p95"]
                if not isinstance(cpu_p95, (float, int)):
                    raise ValueError("Expected numeric p95 CPU time")
                errors = failures(m, before)
                result["metrics"] = m
                print(f"{name} #{repeat}  {m['fps']:.2f} FPS  {m['speed']:.1%} speed  "
                      f"p95 CPU {cpu_p95:.2f} ms  p99 wall {m['wall_p99']:.2f} ms  "
                      f"audio drops {m['underruns']}  shots {m['shots']}  "
                      f"ammo {m['ammo_start']}→{m['ammo_end']}", flush=True)
                if cpu_p95 > 25:
                    print("  Above the 25 ms CPU headroom target", flush=True)
                if before:
                    print(f"  p95 CPU change {cpu_p95 - before['cpu_p95']:+.2f} ms", flush=True)
                    if "draws_mean" in before and "gpu_mean" in before:
                        print(f"  mean draws {before['draws_mean']:.1f} → {m['draws_mean']:.1f}, "
                              f"mean completed GPU time {before['gpu_mean']:.2f} → "
                              f"{m['gpu_mean']:.2f} ms per interval", flush=True)
            except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
                errors = [str(error)]
            result["errors"] = errors
            for error in errors:
                print(f"  FAIL {name}  {error}", flush=True)
            output.write_text(json.dumps(report, indent=2) + "\n")
    covered = {r["case"]["mission"] for r in runs if "metrics" in r}
    missing = [m for n, m in enumerate(MISSIONS, 1) if n not in covered]
    report.update(missing=missing)
    output.write_text(json.dumps(report, indent=2) + "\n")
    print(f"Measured {len(covered)}/{len(MISSIONS)} mission openings or scenes.")
    if missing:
        print("Unmeasured", ", ".join(missing))
    return int(any(r["errors"] for r in runs) or (args.all_missions and bool(missing)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    add = modes.add_parser("add", help="Import a trusted local gameplay state")
    add.add_argument("name")
    add.add_argument("state", type=Path)
    add.add_argument("--disc", type=int, choices=(1, 2), default=1)
    add.add_argument("--mission", type=int, required=True)
    add.add_argument("--start", type=int, help="First logical update after warm-up")
    add.add_argument("--end", type=int)
    controls = add.add_mutually_exclusive_group()
    controls.add_argument("--action", dest="input", action="store_const", const="action-v1")
    controls.add_argument("--hold-fire", dest="input", action="store_const", const="sustained-v1",
                          help="Hold only the right trigger until the end of the replay")
    add.set_defaults(input="neutral")
    modes.add_parser("list")
    test = modes.add_parser("run")
    test.add_argument("names", nargs="*", help="Defaults to the complete local library")
    timing = test.add_mutually_exclusive_group()
    timing.add_argument("--performance", action="store_true",
                        help="Check Performance CPU and graphics command timing")
    timing.add_argument("--original-budget", action="store_true",
                      help="Keep all checks and exercise the original CPU budget as a control")
    test.add_argument("--binary", type=Path, default=BINARY)
    test.add_argument("--compare", type=Path, help="Report from a previous run")
    test.add_argument("--repeat", type=int, default=1)
    test.add_argument("--all-missions", action="store_true", help="Fail if any mission is missing")
    args = parser.parse_args()
    try:
        if args.mode == "add":
            case = register(LIBRARY, args.state, dict(name=args.name, disc=args.disc, mission=args.mission,
                     start=args.start, end=args.end, input=args.input))
            print(case["name"], "updates", case["start"], "to", case["end"])
            return 0
        cases = library(LIBRARY, getattr(args, "names", []))
        if args.mode == "list":
            for case in cases:
                print(case["name"], MISSIONS[case["mission"] - 1], case["input"], case["start"], case["end"])
            return 0
        if args.repeat < 1:
            parser.error("--repeat must be positive")
        if args.original_budget or args.performance:
            for case in cases:
                case["settings"] = dict(SETTINGS, budget=100 if args.original_budget else smoke.PERFORMANCE_CPU)
        return run(args, cases)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    raise SystemExit(main())
