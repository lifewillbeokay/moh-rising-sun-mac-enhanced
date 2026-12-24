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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=int, default=180)
    parser.add_argument("--press", action="store_true", help="Alternate Start and A on pad 1")
    args = parser.parse_args()
    if args.seconds < 6:
        parser.error("Allow at least six seconds for a capture")
    paths = json.loads((ROOT / ".build/discs.json").read_text())
    session = Path(tempfile.mkdtemp(prefix="boot-", dir=ROOT / ".build"))
    print("Test directory", session, flush=True)
    env = dict(os.environ, STATICRECOMP_DISPATCH_SAMPLES="1", RISING_SUN_TEST_DIR=str(session))
    if args.press:
        env["RISING_SUN_PRESS"] = "1"
    else:
        env.pop("RISING_SUN_PRESS", None)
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
        if args.press:
            check_profile(session)
            print("The game saved a profile on the disposable card.")
    except ValueError as error:
        raise SystemExit(f"{error}. Inspect {log}") from error
    print(f"Observed {dispatches} native dispatches, {frames} frames and {len(captures)} captures.")
    print("Inspect the captures to confirm the screen and any input response.")


if __name__ == "__main__":
    main()
