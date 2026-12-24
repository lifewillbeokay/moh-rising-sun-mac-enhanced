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
DEFAULT_SCALE = 3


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
    for path in card.glob("69-GR8E-*.gci"):
        if not path.is_file() or path.is_symlink():
            continue
        with path.open("rb") as save:
            header = save.read(64)
        blocks = int.from_bytes(header[56:58], "big")
        if (header[:6] == b"GR8E69" and 0 < blocks <= 2043
                and path.stat().st_size == 64 + blocks * 8192):
            return
    raise ValueError("No intact Rising Sun profile on the disposable card")


def check_features(log, session, captures):
    """Check real guest effects and two independent state round trips."""
    for marker in (
        "panel=1 prompts=1", "quick_rewind=1", "paused=1",
        "slot_rewind=1 resumed=1", "callback=1",
    ):
        if f"[options] {marker}" not in log:
            raise ValueError(f"Missing settings evidence {marker}")
    for slot in ("quick", "slot-1"):
        path = session / "StateSaves" / f"GR8E69-{slot}.sav"
        if not path.is_file() or path.stat().st_size < 1024:
            raise ValueError(f"Missing state {slot}")
        with path.open("rb") as state:
            if state.read(6) != b"GR8E69":
                raise ValueError(f"Incorrect state {slot}")
    if log.count("[galaxypad-checkpoint] released_undo_bytes=") < 3:
        raise ValueError("Incomplete state restores")
    yaw = {}
    modes = set()
    for line in log.splitlines():
        if not line.startswith("[features] "):
            continue
        row = dict(re.findall(r"(\w+)=([-\d.]+)", line))
        modes.add((row["ratio"], row["samples"]))
        if row["foot"] == "1" and row["wide"] == "1":
            yaw[int(row["flags"])] = float(row["yaw"])
    if not {(2, 2), (2, 4), (1, 2), (3, 2)} <= {(int(a), int(b)) for a, b in modes}:
        raise ValueError("Missing live aspect or MSAA transition")
    if not {35, 39, 103, 127} <= yaw.keys():
        raise ValueError("Incomplete camera, aim, zoom or HUD coverage")
    for before, after, delta in ((35, 39, 0.014), (39, 103, 0.007)):
        if abs(yaw[before] - yaw[after] - delta) > 0.0001:
            raise ValueError("Unexpected guest turn from a seven-point mouse movement")
    by_name = {p.stem: p for p in captures}
    for name, aspect in (("enhanced-16x10", 1.6), ("enhanced-21x9", 21/9),
                         ("enhanced-gameplay", 16/9)):
        if name not in by_name:
            raise ValueError(f"Missing frame {name}")
        with by_name[name].open("rb") as capture:
            header = capture.read(24)
        width = int.from_bytes(header[16:20], "big")
        height = int.from_bytes(header[20:24], "big")
        if not height or abs(width / height - aspect) > 0.005:
            raise ValueError(f"Incorrect capture dimensions {name}")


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
    window_rates = []
    for i, a in enumerate(rows):
        for b in rows[i + 1 :]:
            if b["us"] - a["us"] >= 5_000_000:
                if b["logical"] <= a["logical"] or b["frames"] <= a["frames"]:
                    raise ValueError("Mission updates or rendering stalled")
                windows.append(rate(a, b))
                dt = (b["us"] - a["us"]) / 1_000_000
                window_rates.extend((b[k] - a[k]) / dt for k in ("frames", "logical"))
                break
    if last["audio"] <= first["audio"]:
        raise ValueError("No active gameplay audio")
    return {
        "seconds": seconds,
        "speed": rate(first, last),
        "lowest": min(windows),
        "highest": max(windows),
        "rate_min": min(window_rates),
        "rate_max": max(window_rates),
        "fps": (last["frames"] - first["frames"]) / seconds,
        "updates": (last["logical"] - first["logical"]) / seconds,
        "underruns": last["underruns"] - first["underruns"],
        "frames": last["frames"] - first["frames"],
        **{k: last[k] - first[k] for k in ("gaps50", "gaps100") if k in first and k in last},
    }


def require_full_speed(metrics):
    if not (
        0.99 <= metrics["speed"] <= 1.01
        and metrics["lowest"] >= 0.95
        and metrics["highest"] <= 1.05
    ):
        raise ValueError("GameCube clock outside real-time tolerance")


def require_pacing(metrics):
    if not (
        29.5 <= metrics["fps"] <= 30.5
        and 29.5 <= metrics["updates"] <= 30.5
        and 28.5 <= metrics["rate_min"]
        and metrics["rate_max"] <= 31.5
    ):
        raise ValueError("Gameplay outside the 30 FPS guardrail")
    if (
        metrics.get("gaps100") != 0
        or "gaps50" not in metrics
        or not 0 <= metrics["gaps50"] <= 0.01 * metrics["frames"]
    ):
        raise ValueError("Enhanced frame pacing guardrail failed")


def measure_deck(log, scale, static_only=False):
    """Replay a private checkpoint, comparing exactly the same game updates."""
    if ("[enhanced] ARM64 rendering ranges active" in log) == static_only:
        raise ValueError("Unexpected deck dispatch mode")
    rows = []
    width = None
    for line in log.splitlines():
        if line.startswith("[enhanced] t="):
            match = re.search(r"\bwidth=(\d+)", line)
            width = int(match[1]) if match else None
        if line.startswith("[probe] "):
            row = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", line)}
            row["width"] = width
            rows.append(row)
            width = None
    # The first VI after a restore can see either the saved update or the
    # next one. Keep the measurement endpoints identical in both cases.
    windows = {1673: (1710, 1920), 1674: (1710, 1920),
               2063: (2140, 2490), 2064: (2140, 2490)}
    if not rows or rows[0].get("logical") not in windows:
        raise ValueError("Expected the opening or first-person deck checkpoint")
    start, end = windows[rows[0]["logical"]]
    rows = rows[start - rows[0]["logical"] : end - rows[0]["logical"] + 1]
    if len(rows) != end - start + 1:
        raise ValueError("Incomplete deck replay")
    for i, row in enumerate(rows, start):
        if (
            row.get("logical") != i or row.get("active") != 1 or row.get("mission") != 1
            or row.get("shell") != 0 or row.get("hz") != 486000000
            or row["width"] != 640 * scale
            or not {"us", "frames", "ticks", "underruns", "gaps50", "gaps100"} <= row.keys()
        ):
            raise ValueError("Discontinuous deck replay or incorrect resolution")
    first, last = rows[0], rows[-1]
    delta = {k: last[k] - first[k] for k in ("frames", "ticks", "underruns", "gaps50", "gaps100")}
    duration = (last["us"] - first["us"]) / 1e6
    rates = []
    for a, b in zip(rows, rows[1:]):
        if b["us"] <= a["us"] or b["ticks"] <= a["ticks"] or b["frames"] < a["frames"]:
            raise ValueError("Discontinuous deck timing")
    for a, b in zip(rows, rows[150:]):
        seconds = (b["us"] - a["us"]) / 1e6
        rates.extend((150 / seconds, (b["frames"] - a["frames"]) / seconds))
    return dict(
        **delta, start=start, end=end, fps=delta["frames"] / duration,
        updates=(end - start) / duration, speed=delta["ticks"] / (duration * first["hz"]),
        rate_min=min(rates), rate_max=max(rates),
    )


def require_enhanced(log, metrics, scale):
    """Prove actual device, graphics and input state in addition to the clock."""
    require_pacing(metrics)
    if "[enhanced] window=1 gamepad=1 snapshot=1" not in log:
        raise ValueError("Missing Enhanced window or virtual Game Controller")
    samples = {}
    for line in log.splitlines():
        if line.startswith("[enhanced] t="):
            row = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", line)}
            if not {"t", "counter", "width", "fps10", "input"} <= row.keys():
                raise ValueError("Incomplete Enhanced sample")
            samples[row["t"]] = row
    alternate = 2 if scale == 1 else 1
    if not any(r["counter"] == 0 and r["width"] == alternate * 640 for r in samples.values()):
        raise ValueError("No live render scale / FPS menu change")
    times = re.findall(r"^\[probe\] t=(\d+) .*?mission=1 ", log, re.MULTILINE)
    play = [samples.get(int(t)) for t in times]
    if not play or any(not r or r["width"] != scale * 640 or r["counter"] != 1 for r in play):
        raise ValueError("Expected fixed render scale and FPS counter during gameplay")
    readings = [r["fps10"] for r in play]
    if sum(280 <= n <= 320 for n in readings) < len(readings) * 0.85:
        raise ValueError("FPS counter did not track gameplay")
    if play[-1].get("pad") != 63:
        raise ValueError(f"Missing in-game PADStatus evidence ({play[-1].get('pad')})")
    if play[-1]["input"] != 255:
        raise ValueError(f"Missing keyboard, mouse or gamepad input (mask {play[-1]['input']})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=int, default=180)
    edition = parser.add_mutually_exclusive_group()
    edition.add_argument("--enhanced", action="store_true", help="Test Enhanced (default)")
    edition.add_argument("--classic", action="store_true", help="Test the Classic proof of concept")
    parser.add_argument("--scale", type=int, choices=range(1, 5), help="Enhanced internal resolution")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--benchmark", action="store_true", help="Enter Day of Infamy and test real-time speed"
    )
    mode.add_argument(
        "--baseline", action="store_true", help="Measure the same route with worker idling disabled"
    )
    mode.add_argument("--press", action="store_true", help="Alternate Start and A on pad 1")
    mode.add_argument("--deck-state", type=Path, help="Replay a trusted local deck state with neutral input")
    parser.add_argument(
        "--static-only", action="store_true",
        help="Measure the previous deck dispatch policy without enforcing the speed target",
    )
    parser.add_argument("--wide", action="store_true",
                        help="Benchmark the deck in 16:9 at 110 percent field width with 2x MSAA")
    parser.add_argument("--features", action="store_true",
                        help="Exercise options and state slots with the first-person combat checkpoint")
    args = parser.parse_args()
    if args.seconds < 6:
        parser.error("Allow at least six seconds for a capture")
    if not args.classic and not args.enhanced:
        args.enhanced = not (args.press or args.baseline)
    if args.scale and not args.enhanced:
        parser.error("--scale requires --enhanced")
    if args.deck_state and (not args.enhanced or not args.deck_state.is_file() or args.seconds < 32):
        parser.error("--deck-state requires Enhanced, a local checkpoint and at least 32 seconds")
    if args.wide and (not args.deck_state or args.static_only or args.features):
        parser.error("--wide requires a timed Enhanced --deck-state run")
    if args.features and (not args.deck_state or args.static_only or args.seconds < 34):
        parser.error("--features requires --deck-state and at least 34 seconds on Enhanced")
    if args.static_only and not args.deck_state:
        parser.error("--static-only requires --deck-state")
    if args.enhanced and (args.press or args.baseline):
        parser.error("Use --benchmark for Enhanced input and display validation")
    name = "Enhanced" if args.enhanced else "Classic"
    binary = ROOT / f".build/Rising Sun {name}.app/Contents/MacOS/RisingSun"
    paths = json.loads((ROOT / ".build/discs.json").read_text())
    session = Path(tempfile.mkdtemp(prefix="boot-", dir=ROOT / ".build"))
    print("Test directory", session, flush=True)
    env = dict(os.environ, STATICRECOMP_DISPATCH_SAMPLES="1", RISING_SUN_TEST_DIR=str(session))
    bench = args.benchmark or args.baseline or bool(args.deck_state)
    for variable in (
        "RISING_SUN_PRESS",
        "RISING_SUN_BENCH",
        "RISING_SUN_WALK",
        "RISING_SUN_BASELINE",
        "RISING_SUN_DECK_STATE",
        "RISING_SUN_STATIC_ONLY",
        "RISING_SUN_FEATURE_TEST",
        "RISING_SUN_WIDE",
    ):
        env.pop(variable, None)
    env.pop("RISING_SUN_SCALE", None)
    if args.scale:
        env["RISING_SUN_SCALE"] = str(args.scale)
    if args.deck_state:
        env.update(RISING_SUN_BENCH="1", RISING_SUN_DECK_STATE=str(args.deck_state.resolve()))
        if args.wide:
            env["RISING_SUN_WIDE"] = "1"
        if args.features:
            env["RISING_SUN_FEATURE_TEST"] = "1"
        if args.static_only:
            env["RISING_SUN_STATIC_ONLY"] = "1"
    elif args.press or bench:
        env["RISING_SUN_PRESS"] = "1"
    if bench and not args.deck_state:
        env.update(RISING_SUN_BENCH="1", RISING_SUN_WALK="1")
    if args.baseline:
        env["RISING_SUN_BASELINE"] = "1"
    log = session / "boot.log"
    with log.open("w") as stream:
        result = subprocess.run(
            [binary, "--smoke", str(args.seconds), *paths],
            env=env,
            stdout=stream,
            stderr=subprocess.STDOUT,
            timeout=args.seconds + 90,
        )
    text = log.read_text(errors="replace")
    if result.returncode:
        raise SystemExit(f"Game exited with {result.returncode}. Inspect {log}")
    captures = list(session.rglob("enhanced-*.png" if args.enhanced and bench else "classic-*.png"))
    try:
        dispatches, frames = check(text, captures)
        if args.features:
            check_features(text, session, captures)
            print("Verified saves, pause, telemetry, controls, aim, zoom, HUD, aspect and MSAA.")
        elif args.deck_state:
            metrics = measure_deck(text, args.scale or DEFAULT_SCALE, args.static_only)
            if args.wide and "wide=1 samples=2 ratio=2" not in text:
                raise ValueError("Missing wide gameplay or 2x MSAA")
            print("Control (original dispatch)" if args.static_only else "Enhanced deck replay")
            print(("Updates {start}–{end}, {speed:.2%} clock, {fps:.2f} FPS, "
                   "{updates:.2f} updates/s, {underruns} DMA underruns, "
                   "{gaps50} intervals ≥50 ms, {gaps100} ≥100 ms.").format(**metrics))
            if not args.static_only:
                require_pacing(metrics)
                if not 0.99 <= metrics["speed"] <= 1.01 or metrics["underruns"]:
                    raise ValueError("Deck clock or audio guardrail failed")
        elif args.press or bench:
            check_profile(session)
            print("The game saved a profile on the disposable card.")
        if bench and not args.deck_state:
            metrics = measure_speed(text)
            print(("Baseline" if args.baseline else name) + " gameplay")
            print(
                (
                    "{seconds:.1f} s, {speed:.2%} clock, five-second range {lowest:.2%} to "
                    "{highest:.2%}, {fps:.2f} FPS, {updates:.2f} updates/s, "
                    "{underruns} DMA underruns"
                ).format(**metrics)
            )
            if args.benchmark:
                if args.enhanced:
                    if "[enhanced] overlay=1" not in text or not (session / "settings.png").is_file():
                        raise ValueError("In-window settings check failed")
                    if not any(
                        p.name == "enhanced-gameplay.png" and p.stat().st_size for p in captures
                    ):
                        raise ValueError("Missing final Enhanced gameplay capture")
                    if not {"gaps50", "gaps100"} <= metrics.keys():
                        raise ValueError("Missing frame pacing data")
                    print(
                        (
                            "Rolling frame and update rates {rate_min:.2f}–{rate_max:.2f}/s, "
                            "intervals ≥50 ms = {gaps50}, ≥100 ms = {gaps100} in {frames} frames."
                        ).format(**metrics)
                    )
                require_full_speed(metrics)
                if args.enhanced:
                    scale = args.scale or DEFAULT_SCALE
                    require_enhanced(text, metrics, scale)
                    print(
                        f"Verified {scale}× throughout gameplay, live display toggles, "
                        "FPS counter, keyboard, mouse and virtual gamepad."
                    )
    except ValueError as error:
        raise SystemExit(f"{error}. Inspect {log}") from error
    print(f"Observed {dispatches} native dispatches, {frames} frames and {len(captures)} captures.")
    print("Inspect the captures to confirm the screen and any input response.")


if __name__ == "__main__":
    main()
