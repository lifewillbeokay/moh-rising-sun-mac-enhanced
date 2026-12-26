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
PERFORMANCE_CPU = 350
PERFORMANCE_GX = 3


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


def check_media(log, scale):
    """Match actual Metal allocations during movie and transition draws."""
    expected = [(0, 160, 112, 2), (1, 160, 112, 2), (2, 320, 224, 2)]
    if scale > 1:
        expected.append((0, 640, 448, 1))
    for unit, w, h, factor in expected:
        marker = f"[media] unit={unit} {w}x{h} -> {w*factor*scale}x{h*factor*scale}"
        if marker not in log.splitlines():
            raise ValueError(f"Missing bicubic pass {marker}")


def check_live_boot(log, scale):
    """Fail if opening gameplay never takes over or drops a draw after takeover."""
    started, last, count = False, None, 0
    copies = blends = 0
    history = None  # The two qualification frames can prime the first blend.
    for line in log.splitlines():
        if not line.startswith(("[eagl-live]", "[eagl-play]")):
            continue
        row = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", line)}
        if line.startswith("[eagl-live]"):
            if started or row.get("begin") != 1 or row.get("checked") != 2:
                raise ValueError("Unexpected native renderer fallback during opening gameplay")
            if (row.get("width"), row.get("height")) != (640 * scale, 448 * scale):
                raise ValueError("Wrong native gameplay render dimensions")
            started = True
            continue
        count += 1
        if (not started or row.get("errors") != 0 or row.get("bridged") != 0 or
                row.get("submitted") != count or row.get("registered") != count or
                not row.get("update") or (last is not None and row["update"] != last + 1)):
            raise ValueError("Discontinuous native output during opening gameplay")
        if not {"history", "requests", "copies", "blends"} <= row.keys():
            raise ValueError("Missing opening framebuffer counters")
        active = bool(row["history"])
        copies += int(active)
        blended = row["blends"] - blends
        if (row["requests"] != copies or row["copies"] != copies or
                not 0 <= blended <= int(active) or
                (blended and history is not None and history != row["history"])):
            raise ValueError("Incorrect opening history copy or stale blend")
        history, blends = row["history"], row["blends"]
        last = row["update"]
    if not count:
        raise ValueError("Missing native renderer takeover during opening gameplay")


def check_layout(row):
    """Check the Enhanced viewport and handoff to the VI deadline."""
    if not {"update", "timed", "mode", "samples", "compared", "equal", "x", "y", "w", "h",
            "width", "height", "views"} <= row.keys():
        raise ValueError("Incomplete native layout evidence")
    x, y, w, h = (row[k] for k in ("x", "y", "w", "h"))
    dx, dy = row["width"] - w, row["height"] - h
    if (row["timed"] != 1 or row["mode"] not in range(4) or row["samples"] not in (1, 2, 4) or
            row["compared"] not in (0, 1) or row["equal"] != row["compared"] or
            row["views"] not in range(4) or min(w, h) < 1 or min(dx, dy) < 0 or
            x != (dx + 1) // 2 or y != (dy + 1) // 2):
        raise ValueError("Invalid native viewport, deadline or reference comparison")


def check_layout_changes(log, features):
    """Match a reference draw and all resolved surfaces for each tested mode."""
    from collections import Counter

    required = {(1, 2), (2, 2), (3, 2), (2, 4)} if features else {(0, 1)}
    seen = set()
    expected, actual = Counter(), Counter()
    for line in log.splitlines():
        if not line.startswith(("[eagl-layout] ", "[eagl-pixels] ")):
            continue
        r = {k: int(v) for k, v in re.findall(r"(\w+)=(-?\d+)", line)}
        if line.startswith("[eagl-layout] "):
            check_layout(r)
            if not r["compared"]:
                continue
            seen.add((r["mode"], r["samples"]))
            for view in range(r["views"] + 1):
                expected[r["update"], view, r["width"], r["height"]] += 1
        else:
            if r.get("changed") != 0:
                raise ValueError("Different final screen pixels during aspect change")
            actual[tuple(r.get(k) for k in ("update", "view", "width", "height"))] += 1
    if not required <= seen or expected != actual:
        raise ValueError("Missing native layout comparison or final screen surface")
    return sum(expected.values())


def check_live_saves(log):
    """Follow the quick and Settings saves through native renderer teardown."""
    live = False
    waiting = {}
    released = set()
    for line in log.splitlines():
        if not line.startswith(("[eagl-live]", "[eagl-defer]", "[eagl-resume-save]")):
            continue
        row = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", line)}
        if line.startswith("[eagl-live]"):
            live = row["begin"] == 1
            if not live and (row["errors"] or row["frames"] != row["registered"] or
                             any(not row["saves"] & (1 << slot) for slot in waiting)):
                raise ValueError("Incomplete native save handoff")
        elif line.startswith("[eagl-defer]"):
            if not live:
                raise ValueError("Deferred save outside direct rendering")
            waiting[row["slot"]] = row["tick"]
        else:
            slot = row["slot"]
            if live or not row["accepted"] or slot not in waiting or row["tick"] < waiting[slot]:
                raise ValueError("Incorrect resumed save")
            del waiting[slot]
            released.add(slot)
    if waiting or not {0, 1} <= released:
        raise ValueError("Missing native quick or Settings save")


def check_features(log, session, captures):
    """Check real guest effects, paused and live state restores and shutdown."""
    if any(int(gap) >= 1000 for gap in re.findall(r"\[pacing\] update=\d+ gap=(\d+)ms", log)):
        raise ValueError("One-second gameplay stall or host pause counted as a frame")
    for marker in (
        "panel=1 prompts=1", "quick_rewind=1", "paused=1",
        "slot_rewind=1 resumed=1", "callback=1", "focus_guard=1",
        "popup=1", "start_restore=1", "orderly_quit=1",
    ):
        if f"[options] {marker}" not in log:
            raise ValueError(f"Missing settings evidence {marker}")
    if ("[options] termination timeout" in log or
            "[enhanced] stopped frames=" not in log.split("[options] orderly_quit=1")[-1]):
        raise ValueError("AppKit quit failed to stop the runtime cleanly")
    paused = log.find("[menu] paused=1 ratio=2 foot=0 playing=0")
    if paused < 0 or "[menu] paused=0 ratio=2 foot=1 playing=1" not in log[paused:]:
        raise ValueError("Start/Return changed the view or failed to resume")
    for slot in ("quick", "slot-1", "slot-2"):
        path = session / "StateSaves" / f"GR8E69-{slot}.sav"
        if not path.is_file() or path.stat().st_size < 1024:
            raise ValueError(f"Missing state {slot}")
        with path.open("rb") as state:
            header = state.read(16)
            if header[:6] != b"GR8E69" or header[12:16] != b"RSD1":
                raise ValueError(f"Incorrect state or disc for {slot}")
    if log.count("[galaxypad-checkpoint] released_undo_bytes=") < 4:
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
                         ("enhanced-paused", 16/9), ("enhanced-gameplay", 16/9)):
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
        or metrics.get("late_updates", 0) > 0.01 * metrics["frames"]
        or "gaps50" not in metrics
        or not 0 <= metrics["gaps50"] <= 0.01 * metrics["frames"]
    ):
        raise ValueError("Enhanced frame pacing guardrail failed")


def measure_deck(log, scale, static_only=False, original_budget=False, wide_samples=None,
                 window=None, performance=False):
    """Replay a private checkpoint, comparing exactly the same game updates."""
    if ("[enhanced] ARM64 rendering ranges active" in log) == static_only:
        raise ValueError("Unexpected deck dispatch mode")
    rows = []
    width = budget = display = gx = None
    for line in log.splitlines():
        if line.startswith("[enhanced] t="):
            match = re.search(r"\bwidth=(\d+)", line)
            width = int(match[1]) if match else None
            match = re.search(r"\bbudget=(\d+\.\d+)\b", line)
            budget = float(match[1]) if match else None
            match = re.search(r"\bgx=(\d+\.\d+)\b", line)
            gx = float(match[1]) if match else None
        if line.startswith("[features] "):
            display = dict(re.findall(r"(wide|ratio|samples)=(\d+)\b", line))
        if line.startswith("[probe] "):
            row = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", line)}
            row["width"], row["budget"], row["display"], row["gx"] = width, budget, display, gx
            rows.append(row)
            width = budget = display = gx = None
    # The first VI after a restore can see either the saved update or the
    # next one. Keep the measurement endpoints identical in both cases.
    windows = {
        1673: (1710, 1920), 1674: (1710, 1920),  # first deck explosion
        2063: (2140, 2490), 2064: (2140, 2490),  # first-person combat
        9599: (9640, 9990), 9600: (9640, 9990),  # late deck near gun
        619: (645, 995), 620: (645, 995),        # boat, includes explosion at 650
    }
    if not rows or (window is None and rows[0].get("logical") not in windows):
        raise ValueError("Expected a known deck or boat checkpoint")
    start, end = window if window is not None else windows[rows[0]["logical"]]
    if end - start < 150 or rows[0].get("logical", start + 1) > start:
        raise ValueError("Replay must begin before the window and cover at least 150 updates")
    rows = rows[start - rows[0]["logical"] : end - rows[0]["logical"] + 1]
    if len(rows) != end - start + 1:
        raise ValueError("Incomplete deck replay")
    expected_cpu = PERFORMANCE_CPU / 100 if performance else 1.5
    if static_only or original_budget:
        expected_cpu = 1.0
    for i, row in enumerate(rows, start):
        if wide_samples and row["display"] != {"wide": "1", "ratio": "2", "samples": str(wide_samples)}:
            raise ValueError("Incorrect aspect or sample count during replay")
        if (
            row.get("logical") != i or row.get("active") != 1 or row.get("mission") != 1
            or row.get("shell") != 0 or row.get("hz") != 486000000
            or row["width"] != 640 * scale
            or row["budget"] != expected_cpu
            or (row["gx"] != PERFORMANCE_GX if performance else row["gx"] not in (None, 1.0))
            or not {"us", "frames", "ticks", "underruns", "gaps50", "gaps100"} <= row.keys()
        ):
            raise ValueError("Discontinuous replay, wrong resolution or wrong CPU or graphics budget")
    first, last = rows[0], rows[-1]
    delta = {k: last[k] - first[k] for k in ("frames", "ticks", "underruns", "gaps50", "gaps100")}
    duration = (last["us"] - first["us"]) / 1e6
    # Each normal update spans two NTSC fields. Count missed retraces in
    # guest time even when catch-up hides them in the host frame counter.
    late_updates = 0
    rates = []
    for a, b in zip(rows, rows[1:]):
        if b["us"] <= a["us"] or b["ticks"] <= a["ticks"] or b["frames"] < a["frames"]:
            raise ValueError("Discontinuous deck timing")
        if (b["ticks"] - a["ticks"]) * 24 > first["hz"]:  # > 41.67 ms
            late_updates += 1
    for a, b in zip(rows, rows[150:]):
        seconds = (b["us"] - a["us"]) / 1e6
        rates.extend((150 / seconds, (b["frames"] - a["frames"]) / seconds))
    return dict(
        **delta, start=start, end=end, fps=delta["frames"] / duration, late_updates=late_updates,
        updates=(end - start) / duration, speed=delta["ticks"] / (duration * first["hz"]),
        rate_min=min(rates), rate_max=max(rates),
    )


def check_budget_transition(log):
    """The fresh campaign should reach boosted play without rebuilding the JIT."""
    previous = None
    for line in log.splitlines():
        if line.startswith("[runtime] Dispatcher is ") and previous == "1.00":
            previous = None
        if not line.startswith("[enhanced] t="):
            continue
        match = re.search(r"\bbudget=(\d+\.\d+)\b", line)
        if not match:
            raise ValueError("Missing CPU budget in Enhanced benchmark")
        if match[1] == "1.50":
            if previous != "1.00":
                raise ValueError("CPU budget transition missing or rebuilt the dispatcher")
            return
        previous = match[1]
    raise ValueError("Enhanced CPU budget never activated")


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
    parser.add_argument("--check-pointer", action="store_true",
                        help="Test Enhanced front-end clicks (--benchmark) or Start tabs (--features)")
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
    mode.add_argument("--deck-state", type=Path, help="Replay a trusted local deck or boat state")
    parser.add_argument(
        "--static-only", action="store_true",
        help="Measure the previous deck dispatch policy without enforcing the speed target",
    )
    parser.add_argument("--original-budget", action="store_true",
                        help="Time Enhanced dispatch at the original GameCube CPU budget")
    display = parser.add_mutually_exclusive_group()
    display.add_argument("--widescreen", action="store_true",
                         help="Replay at 16:9, 100 percent field width and MSAA off")
    display.add_argument("--wide", action="store_true",
                         help="Benchmark the deck in 16:9 at 110 percent field width with 2x MSAA")
    parser.add_argument("--filter-media", action="store_true",
                        help="Require the optional movie and loading-art filter during fresh boot")
    parser.add_argument("--features", action="store_true",
                        help="Exercise options and state slots with the first-person combat checkpoint")
    parser.add_argument("--check-layout", action="store_true",
                        help="Compare native layouts and all views offscreen during boot or --features")
    args = parser.parse_args()
    if args.seconds < 6:
        parser.error("Allow at least six seconds for a capture")
    if not args.classic and not args.enhanced:
        args.enhanced = not (args.press or args.baseline)
    if args.check_layout and not (args.enhanced and (args.features or (args.benchmark and not args.deck_state))):
        parser.error("--check-layout requires an Enhanced fresh benchmark or --features run")
    if args.filter_media and not args.benchmark:
        parser.error("--filter-media requires a fresh --benchmark")
    if args.scale and not args.enhanced:
        parser.error("--scale requires --enhanced")
    if args.deck_state and (not args.enhanced or not args.deck_state.is_file() or args.seconds < 32):
        parser.error("--deck-state requires Enhanced, a local checkpoint and at least 32 seconds")
    if (args.wide or args.widescreen or args.original_budget) and (
        not args.deck_state or args.static_only or args.features
    ):
        parser.error("Display and CPU comparisons require a timed Enhanced --deck-state run")
    if args.features and (not args.deck_state or args.static_only or args.seconds < 39):
        parser.error("--features requires --deck-state and at least 39 seconds on Enhanced")
    if args.static_only and not args.deck_state:
        parser.error("--static-only requires --deck-state")
    if args.check_pointer and not (args.enhanced and (args.features or
                                                     (args.benchmark and not args.deck_state))):
        parser.error("--check-pointer requires a fresh Enhanced benchmark or --features")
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
        "RISING_SUN_MENU_TEST",
        "RISING_SUN_BENCH",
        "RISING_SUN_LAYOUT_TEST",
        "RISING_SUN_WALK",
        "RISING_SUN_BASELINE",
        "RISING_SUN_DECK_STATE",
        "RISING_SUN_STATIC_ONLY",
        "RISING_SUN_FEATURE_TEST",
        "RISING_SUN_WIDE",
        "RISING_SUN_16_9",
        "RISING_SUN_ORIGINAL_BUDGET",
        "RISING_SUN_PERFORMANCE",
        "RISING_SUN_FILTER_MEDIA",
        "RISING_SUN_PROFILE",
        "RISING_SUN_PROFILE_END",
        "RISING_SUN_SECOND_DISC",
        "RISING_SUN_ACTION_START",
    ):
        env.pop(variable, None)
    env.pop("RISING_SUN_SCALE", None)
    if args.check_pointer:
        env["RISING_SUN_MENU_TEST"] = "1"
    if args.check_layout:
        env.update(RISING_SUN_LAYOUT_TEST="1", RISING_SUN_EAGL="direct",
                   RISING_SUN_OFFSCREEN="1", RISING_SUN_PRESENTATION="3")
    if args.filter_media:
        env["RISING_SUN_FILTER_MEDIA"] = "1"
    if args.scale:
        env["RISING_SUN_SCALE"] = str(args.scale)
    if args.deck_state:
        env.update(RISING_SUN_BENCH="1", RISING_SUN_DECK_STATE=str(args.deck_state.resolve()))
        if args.wide:
            env["RISING_SUN_WIDE"] = "1"
        if args.widescreen:
            env["RISING_SUN_16_9"] = "1"
        if args.original_budget:
            env["RISING_SUN_ORIGINAL_BUDGET"] = "1"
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
        if args.check_pointer:
            page = "pause" if args.features else "front"
            if f"[pointer] verified={page}" not in text:
                raise ValueError(f"Pointer test did not observe the requested {page} menu changes")
            print(f"Verified {page} menu hover and click via original menu selection.")
        if args.check_layout:
            count = check_layout_changes(text, args.features)
            print(f"Verified native screen layout and {count} reference surfaces.")
        if args.features:
            check_features(text, session, captures)
            if env.get("RISING_SUN_EAGL") == "direct":
                check_live_saves(text)
            print("Verified saves, pause, telemetry, controls, aim, zoom, HUD, aspect and MSAA.")
        elif args.deck_state:
            samples = 2 if args.wide else 1 if args.widescreen else None
            metrics = measure_deck(text, args.scale or DEFAULT_SCALE, args.static_only,
                                   args.original_budget, samples)
            if args.static_only:
                print("Control (original dispatch)")
            elif args.original_budget:
                print("Control (original CPU budget)")
            else:
                print("Enhanced replay")
            print(("Updates {start}–{end}, {speed:.2%} clock, {fps:.2f} FPS, "
                   "{updates:.2f} updates/s, {underruns} DMA underruns, "
                   "{late_updates} late game updates, {gaps50} intervals ≥50 ms, "
                   "{gaps100} ≥100 ms.").format(**metrics))
            if not args.static_only and not args.original_budget:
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
                    if "[enhanced] menus=1" not in text:
                        raise ValueError("Native app and View menu checks failed")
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
                    if args.filter_media:
                        check_media(text, scale)
                    if env.get("RISING_SUN_EAGL") == "direct":
                        check_live_boot(text, scale)
                    check_budget_transition(text)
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
