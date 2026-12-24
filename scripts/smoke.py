#!/usr/bin/env python3
"""Exercise the packaged Mac game with a disposable card and capture local evidence."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / ".build/Rising Sun Classic.app"
BINARY = APP / "Contents/MacOS/RisingSun"


def check(log, captures):
    shutdown = re.search(r"\[staticrecomp\] shutdown: native=(\d+)", log)
    if not shutdown or int(shutdown[1]) < 1:
        raise ValueError("No confirmed native dispatches")
    sites = re.findall(r"dispatch-site pc=([a-f0-9]+) samples=\d+", log)
    if not any(0x80035300 <= int(pc, 16) < 0x80295994 for pc in sites):
        raise ValueError("No sampled native dispatch in the game's main ELF")
    frames = [int(value) for value in re.findall(r"active=1 frames=(\d+)", log)]
    if len(frames) < 2 or max(frames) < 30 or frames[-1] <= frames[0]:
        raise ValueError("No sustained frame progression with the game module active")
    if not re.search(r"active=1 .*draws=[1-9][0-9]{2,} ", log):
        raise ValueError("No scene with at least 100 draw calls beyond the loading screens")
    if not re.search(r"active=1 .*audio=[1-9]", log):
        raise ValueError("No non-silent audio frames")
    if not any(path.stat().st_size > 0 for path in captures):
        raise ValueError("No local frame capture")
    return int(shutdown[1]), max(frames)


def check_profile(session):
    card = session / "GC/USA/Card A"
    if not any(p.is_file() and p.stat().st_size for p in card.glob("69-GR8E-*.gci")):
        raise ValueError("No new Rising Sun profile on the disposable card")


def measure_speed(log):
    """Measure the longest uninterrupted unpaused campaign interval."""
    blocks = []
    current = []
    for line in log.splitlines():
        if not line.startswith("[probe] "):
            continue
        row = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", line)}
        if not (row.get("mission") == row.get("active") == 1 and row.get("shell") == 0):
            current = []
            continue
        if row.get("hz") != 486_000_000:
            raise ValueError("Unexpected GameCube clock")
        if not {"us", "ticks", "frames", "logical", "audio", "underruns"} <= row.keys():
            raise ValueError("Incomplete timing sample")
        if current and row["logical"] < current[-1]["logical"]:
            current = []
        if not current:
            blocks.append(current)
        current.append(row)

    def duration(rows):
        return (rows[-1]["us"] - rows[0]["us"]) / 1_000_000

    if not blocks or max(map(duration, blocks)) < 30:
        raise ValueError("Need at least 30 consecutive seconds of unpaused gameplay")
    rows = max(blocks, key=duration)
    for a, b in zip(rows, rows[1:]):
        if not 0 < b["us"] - a["us"] <= 2_500_000 or b["ticks"] <= a["ticks"]:
            raise ValueError("Discontinuous clock samples")

    def rate(a, b):
        return (b["ticks"] - a["ticks"]) / (a["hz"] * (b["us"] - a["us"]) / 1_000_000)

    first, last = rows[0], rows[-1]
    seconds = duration(rows)
    windows = []
    for i, a in enumerate(rows):
        for b in rows[i + 1 :]:
            if b["us"] - a["us"] >= 5_000_000:
                if b["logical"] <= a["logical"] or b["frames"] <= a["frames"]:
                    raise ValueError("Mission updates or rendering stalled")
                windows.append(rate(a, b))
                break
    if last["audio"] <= first["audio"]:
        raise ValueError("No active gameplay audio")
    return {
        "seconds": seconds,
        "speed": rate(first, last),
        "lowest": min(windows),
        "highest": max(windows),
        "fps": (last["frames"] - first["frames"]) / seconds,
        "updates": (last["logical"] - first["logical"]) / seconds,
        "underruns": last["underruns"] - first["underruns"],
    }


def require_full_speed(metrics):
    if not (
        0.99 <= metrics["speed"] <= 1.01
        and metrics["lowest"] >= 0.95
        and metrics["highest"] <= 1.05
    ):
        raise ValueError("GameCube clock outside real-time tolerance")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=int, default=180)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--benchmark", action="store_true", help="Enter Day of Infamy and test real-time speed"
    )
    mode.add_argument(
        "--baseline", action="store_true", help="Measure the same route with worker idling disabled"
    )
    mode.add_argument("--press", action="store_true", help="Alternate Start and A on pad 1")
    args = parser.parse_args()
    if args.seconds < 6:
        parser.error("Allow at least six seconds for a capture")
    paths = json.loads((ROOT / ".build/discs.json").read_text())
    session = Path(tempfile.mkdtemp(prefix="boot-", dir=ROOT / ".build"))
    print("Test directory", session, flush=True)
    env = dict(os.environ, STATICRECOMP_DISPATCH_SAMPLES="1", RISING_SUN_TEST_DIR=str(session))
    bench = args.benchmark or args.baseline
    for variable in (
        "RISING_SUN_PRESS",
        "RISING_SUN_BENCH",
        "RISING_SUN_WALK",
        "RISING_SUN_BASELINE",
    ):
        env.pop(variable, None)
    if args.press or bench:
        env["RISING_SUN_PRESS"] = "1"
    if bench:
        env.update(RISING_SUN_BENCH="1", RISING_SUN_WALK="1")
    if args.baseline:
        env["RISING_SUN_BASELINE"] = "1"
    log = session / "boot.log"
    with log.open("w") as stream:
        result = subprocess.run(
            [BINARY, "--smoke", str(args.seconds), *paths],
            env=env,
            stdout=stream,
            stderr=subprocess.STDOUT,
            timeout=args.seconds + 90,
        )
    text = log.read_text(errors="replace")
    if result.returncode:
        raise SystemExit(f"Game exited with {result.returncode}. Inspect {log}")
    captures = list(session.rglob("classic-*.png"))
    try:
        dispatches, frames = check(text, captures)
        if args.press or bench:
            check_profile(session)
            print("The game saved a profile on the disposable card.")
        if bench:
            metrics = measure_speed(text)
            print(("Baseline" if args.baseline else "Classic") + " gameplay")
            print(
                (
                    "{seconds:.1f} s, {speed:.2%} clock, five-second range {lowest:.2%} to "
                    "{highest:.2%}, {fps:.2f} FPS, {updates:.2f} updates/s, "
                    "{underruns} DMA underruns"
                ).format(**metrics)
            )
            if args.benchmark:
                require_full_speed(metrics)
    except ValueError as error:
        raise SystemExit(f"{error}. Inspect {log}") from error
    print(f"Observed {dispatches} native dispatches, {frames} frames and {len(captures)} captures.")
    print("Inspect the captures to confirm the screen and any input response.")


if __name__ == "__main__":
    main()
