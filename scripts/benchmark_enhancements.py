#!/usr/bin/env python3
"""Replay registered checkpoints at Performance timing, adding one change per stage."""

import argparse
import json
import math
import re
import subprocess
import tempfile
from itertools import pairwise
from pathlib import Path
from typing import TypedDict

if __package__:
    from . import performance as perf
else:
    import performance as perf


STAGES = ("baseline", "batch", "dispatch", "native", "independent", "smooth", "scene", "eagl")


def switches(stage):
    env = dict(RISING_SUN_BATCH_STATS="1", RISING_SUN_PRESENTATION=str(min(3, max(0, stage - 3))))
    for number, name in enumerate(("BATCH", "DISPATCH", "NATIVE"), 1):
        if stage < number:
            env[f"RISING_SUN_NO_{name}_OPT"] = "1"
    if stage < 6:
        env["RISING_SUN_NO_NATIVE_RENDERER"] = "1"
    else:
        env.update(RISING_SUN_MATERIAL_STATS="1", RISING_SUN_SKIN_STATS="1")
    if stage >= 7:
        env["RISING_SUN_EAGL"] = "native"
    return env


class Presentation(TypedDict):
    presented_fps: float | None
    scene_draws: int
    worker_draws: int
    scene_poses: int
    presented: int
    dropped: int
    middle: int
    missing_real: int
    gap_p95_ms: float | None
    gap_max_ms: float | None
    motion_frames: int
    accepted: int
    poses: int
    changed: int
    pairs: int
    batch_updates: int
    batch_draws: int
    fused: int


def presentation(log: str, case: perf.Window) -> Presentation:
    # Each drawable is tagged with its producer's logical update. Callbacks
    # can arrive out of order. Exclude warm-up and the first post-window update.
    start, end = case["start"], case["end"]

    def rows(pattern):
        for match in re.finditer(pattern, log, re.M):
            row = tuple(map(int, match.groups()))
            if start <= row[0] < end:
                yield row

    frames = list(rows(r"^\[shown\] update=(\d+) middle=([01]) us=(\d+)$"))
    shown = sorted(us for _, _, us in frames if us)
    gaps = sorted((b - a) / 1000 for a, b in pairwise(shown))
    duration = shown[-1] - shown[0] if shown else 0
    motion = list(rows(r"^\[motion\] update=(\d+) accepted=(\d+) poses=(\d+) changed=(\d+) pair=([01])$"))
    scenes = list(rows(r"^\[native-scene\] update=(\d+) samples=(\d+) draws=(\d+) poses=(\d+) worker=([01])$"))
    # Only include complete batch logging intervals. Use timing.draws_mean
    # from perf.measure for the exact window including both partial intervals.
    batches = [r for r in rows(r"^\[batch\] (\d+)\.\.(\d+) draws=(\d+) fused=(\d+)$") if r[1] <= end]
    return Presentation(
        presented_fps=1e6 * len(gaps) / duration if duration else None,
        scene_draws=sum(samples * draws for _, samples, draws, _, _ in scenes),
        worker_draws=sum(samples * draws for _, samples, draws, _, worker in scenes if worker),
        scene_poses=sum(poses for _, _, _, poses, _ in scenes),
        presented=len(shown), dropped=len(frames) - len(shown),
        middle=sum(mid for _, mid, us in frames if us),
        missing_real=end - start - len({n for n, mid, _ in frames if not mid}),
        gap_p95_ms=gaps[math.ceil(len(gaps) * .95) - 1] if gaps else None,
        gap_max_ms=max(gaps, default=None),
        motion_frames=len(motion), accepted=sum(r[1] for r in motion), poses=sum(r[2] for r in motion),
        changed=sum(r[3] for r in motion), pairs=sum(r[4] for r in motion),
        batch_updates=sum(r[1] - r[0] for r in batches),
        batch_draws=sum(r[2] for r in batches), fused=sum(r[3] for r in batches),
    )


def native_samples(log):
    # These periodic counters have different sampling intervals and can
    # reset on a restore. Preserve the final complete sample of each
    # subsystem separately from the per-update, windowed display metrics.
    samples = {}
    for match in re.finditer(r"^\[(geometry|materials|skin|eagl)\] (.+)$", log, re.M):
        row = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", match[2])}
        if "draws" in row or (match[1] == "eagl" and "submitted" in row and "mismatches" in row):
            samples[match[1]] = row
    return samples


def compare(result, baseline, label):
    # Ordinary performance reports have one run per case/repeat. A previous
    # staircase report also needs the same stage. Never pair by case name alone.
    try:
        before = perf.reference(baseline, result["case"], result["repeat"])
        if before is None:
            raise ValueError("No baseline")
        now = result["metrics"]
        timer_delta = now["timer"] - before["timer"]
        changed = [key for key in ("pad", "shots", "ammo_start", "ammo_end", "events")
                   if now[key] != before[key]]
        if abs(timer_delta) > 1:
            changed.append("timer")
        delta = now["cpu_p95"] - before["cpu_p95"]
        result[label] = dict(parity=not changed, changed=changed, timer_delta=timer_delta,
                             cpu_p95_delta_ms=delta)
        status = "match" if not changed else "changed " + ", ".join(changed)
        print(f"  {label}  counters {status}  timer {timer_delta:+d}  CPU p95 {delta:+.2f} ms")
        if changed:
            result["errors"].append(f"{label} counter mismatch: {', '.join(changed)}")
        if delta > max(1, before["cpu_p95"] * .10):
            result["errors"].append(f"{label} p95 CPU regression")
    except (KeyError, ValueError, TypeError) as error:
        result["errors"].append(f"{label} comparison unavailable: {error}")


def trial(result, directory, binary):
    case, stage, errors = result["case"], result["stage"], result["errors"]
    directory.mkdir()
    state = perf.LIBRARY / (case["sha256"] + ".sav")
    log = perf.launch(case, directory, binary, state, extra_env=result["switches"])
    display = result["display"] = presentation(log, case)
    if stage >= 6:
        result["native_samples"] = native_samples(log)
    if stage >= 7:
        samples = [(int(t), int(n)) for t, n in re.findall(
            r"^\[eagl\] update=(\d+) .*? submitted=(\d+) ", log, re.M)
            if case["start"] <= int(t) <= case["end"]]
        if len(samples) < 2 or samples[-1][1] <= samples[0][1]:
            errors.append("No EAGL mesh submissions confirmed in the measured interval")
    if display["presented_fps"] is None:
        errors.append("Insufficient presentation timestamps")
    if display["missing_real"]:
        errors.append(f"Missing real frame callbacks: {display['missing_real']}")
    if stage >= 5 and not (display["pairs"] and display["middle"] and display["changed"]):
        errors.append("No evidence of paired scenes and presented intermediate frames")
    if stage >= 6 and not (display["scene_draws"] and display["scene_poses"]):
        errors.append("No native scene passes with motion")
    if stage < 5 and display["middle"]:
        errors.append("Unexpected intermediate frames")
    try:
        perf.smoke.check(log, directory.rglob("enhanced-gameplay*.png"))
    except ValueError as error:
        errors.append(str(error))
    metrics = result["metrics"] = perf.measure(log, case)
    errors.extend(perf.failures(metrics))
    fps = display["presented_fps"]
    shown = f"{fps:.2f}" if fps is not None else "n/a"
    print(f"  FPS game {metrics['fps']:.2f}  shown {shown}  speed {metrics['speed']:.1%}  "
          f"CPU mean/p95 {metrics['cpu_mean']:.2f}/{metrics['cpu_p95']:.2f} ms  "
          f"wait {metrics['wait_mean']:.2f} ms  GPU {metrics['gpu_mean']:.2f} ms  "
          f"draws {metrics['draws_mean']:.1f}  dropped {display['dropped']}  "
          f"middle {display['middle']}  audio underruns {metrics['underruns']}", flush=True)


def run(args, cases):
    previous = json.loads(args.compare.read_text())["runs"] if args.compare else None
    stages = sorted(args.stages)
    runs = []
    report = dict(binary_sha256=perf.digest(args.binary), stages=stages, runs=runs)
    root = Path(tempfile.mkdtemp(prefix="enhancements-", dir=perf.BUILD))
    output = root / "report.json"
    print("Report", output, flush=True)
    for repeat in range(1, args.repeat + 1):
        for original in cases:
            case = dict(original, settings=dict(original["settings"], budget=perf.smoke.PERFORMANCE_CPU))
            group = []
            for stage in (stages if repeat % 2 else reversed(stages)):
                name = f"{case['name']}-{repeat}-{stage}-{STAGES[stage]}"
                print(name, flush=True)
                errors: list[str] = []
                result = dict(case=case, repeat=repeat, stage=stage, mode=STAGES[stage],
                              switches=switches(stage), errors=errors)
                runs.append(result)
                group.append(result)
                try:
                    if perf.digest(args.binary) != report["binary_sha256"]:
                        raise ValueError("Binary changed during the benchmark")
                    trial(result, root / name, args.binary)
                except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
                    errors.append(str(error))
                output.write_text(json.dumps(report, indent=2) + "\n")
            # The reference may have run last. A failed comparison must not
            # suppress timings or prevent any other stage from running.
            anchor = dict(runs=[r for r in group if r["stage"] == stages[0]])
            for result in group:
                stage = result["stage"]
                print(f"{case['name']} #{repeat} stage {stage}", flush=True)
                if "metrics" in result:
                    if stage != stages[0]:
                        compare(result, anchor, f"stage_{stages[0]}")
                    if previous is not None:
                        matches = [r for r in previous if r.get("stage", stage) == stage]
                        compare(result, dict(runs=matches), "previous")
                for error in result["errors"]:
                    print("  FAIL", error, flush=True)
            output.write_text(json.dumps(report, indent=2) + "\n")
    return int(any(r["errors"] for r in runs))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="Defaults to all registered checkpoints")
    parser.add_argument("--stages", nargs="+", type=int, choices=range(len(STAGES)),
                        default=list(range(7)),
                        help="Cumulative stages: " + ", ".join(f"{i} {n}" for i, n in enumerate(STAGES)))
    parser.add_argument("--binary", type=Path, default=perf.BINARY)
    parser.add_argument("--repeat", type=int, default=1, help="Even rounds reverse stage order")
    parser.add_argument("--compare", type=Path, help="Prior performance or enhancements report.json")
    args = parser.parse_args()
    if args.repeat < 1 or len(set(args.stages)) != len(args.stages):
        parser.error("Use a positive repeat count and distinct stages")
    try:
        return run(args, perf.library(perf.LIBRARY, args.names))
    except (OSError, ValueError, KeyError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    raise SystemExit(main())
