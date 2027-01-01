#!/usr/bin/env python3
"""Compare Enhanced EAGL replays against the same binary with EAGL capture off.

Screenshots force GPU readback. Use benchmark_enhancements for timing instead.
"""

import argparse
import json
import re
import subprocess
import tempfile
from enum import IntEnum
from itertools import pairwise
from pathlib import Path
from typing import Literal, NamedTuple, TypedDict, overload

if __package__:
    from . import benchmark_enhancements as bench
    from . import performance as perf
else:
    import benchmark_enhancements as bench
    import performance as perf


MOTION = ("off", "independent", "smooth", "native")
CAMPAIGN = ("pearl-slot2", "deck-combat", "fall", "midnight", "pistol",
            "singapore", "gold", "kwai", "carrier")


def counters(log, tag):
    return [dict((k, int(v)) for k, v in re.findall(r"(\w+)=(\d+)", line))
            for line in log.splitlines() if line.startswith(f"[{tag}] ")]


def samples(log, mode, case):
    if "[capture] synchronous pipelines" not in log.splitlines():
        raise ValueError("Missing deterministic shader mode for image comparison")
    rows = counters(log, "eagl")
    if mode == "off":
        if rows:
            raise ValueError("EAGL active during reference replay")
        return {}
    if not rows or any(row["mismatches"] for row in rows):
        raise ValueError("Missing mesh data or a vertex comparison failed")
    window = [row for row in rows if case["start"] <= row["update"] <= case["end"]]
    if len(window) < 2 or window[-1]["submitted"] <= window[0]["submitted"]:
        raise ValueError("No confirmed native mesh draws in replay window")
    if mode == "verify":
        if any(row["verified"] != row["submitted"] for row in rows):
            raise ValueError("Unverified EAGL mesh")
        if not re.search(r"^\[eagl-confirmed\] .* pixels=[1-9]\d*$", log, re.M):
            raise ValueError("No verified mesh with independent Metal coverage")
    return rows[-1]


def draw_sample(log, stats):
    # A stale pose silently falls back to the original matrix. RGB can then
    # match even though a previously verified draw stopped using native state.
    rows = counters(log, "eagl-draw")
    if not rows or rows[-1].get("update") != stats["update"] or not stats["submitted"]:
        raise ValueError("Missing paired EAGL draw counters")
    row = rows[-1]
    for field in ("transforms", "projection", "textures", "material"):
        if row.get(field) != stats["submitted"]:
            raise ValueError(f"Unmatched EAGL {field} at update {stats['update']}")
    return row


class FrameCounts(TypedDict):
    pixels: int
    changed: int
    maximum: int


class FrameDifference(FrameCounts):
    absolute_rgb: int
    mean_rgb_error: float
    peak: dict[str, float | tuple[int, ...] | None] | None


@overload
def compare_frame(reference: Path, candidate: Path, *, scene_size: tuple[int, int]) -> FrameDifference: ...


@overload
def compare_frame(reference: Path, candidate: Path, *, scene_size: None = None) -> FrameCounts: ...


def compare_frame(reference: Path, candidate: Path, *, scene_size: tuple[int, int] | None = None) -> FrameCounts:
    from PIL import Image, ImageChops

    with Image.open(reference) as a, Image.open(candidate) as b:
        if a.size != b.size:
            raise ValueError("Capture dimensions changed")
        a, b = a.convert("RGB"), b.convert("RGB")
    if a.getcolors(maxcolors=1) is not None:
        raise ValueError("Empty reference frame")
    if scene_size is not None:
        if a.size != scene_size:
            raise ValueError("Scene size changed")
        if b.getcolors(maxcolors=1) is not None:
            raise ValueError("Empty independent scene")
    diff = ImageChops.difference(a, b)
    red, green, blue = diff.split()
    worst = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    histogram = worst.histogram()
    maximum = max(i for i, count in enumerate(histogram) if count)
    counts = FrameCounts(pixels=a.width * a.height, changed=sum(histogram[1:]), maximum=maximum)
    if scene_size is None:
        return counts
    # A subpixel spark can disappear while a rounded mean still reads 0.000.
    # Keep the first peak and the exact sum per scene.
    total = sum((i % 256) * count for i, count in enumerate(diff.histogram()))
    peak = None
    if maximum:
        y, x = divmod(worst.tobytes().index(maximum), a.width)
        peak = dict(x=x, y=y, reference=a.getpixel((x, y)), native=b.getpixel((x, y)))
    return FrameDifference(**counts, absolute_rgb=total, mean_rgb_error=total / (3 * counts["pixels"]), peak=peak)


SCENE_ERRORS = ("differences", "skipped", "mesh_misses", "actor_misses", "particle_misses", "immediate_misses")


def scene_samples(log, updates, checkpoint=None):
    rows = counters(log, "eagl-scene")
    if [row["update"] for row in rows] != list(updates):
        raise ValueError("Missing, repeated or unordered independent scene")
    for row in rows:
        if (not all(row[k] for k in ("saved", "draws", "triangles")) or
                any(row[k] for k in (*SCENE_ERRORS, "changed_rgb", "unclaimed")) or
                row["replay_draws"] != row["draws"] or row["fast_quads"] > row["quads"] or
                row["draws"] != row["meshes"] + row["reused"] or
                row["static_draws"] > row["draws"] or row["hud"] > row["draws"] or
                row["colors"] + row["arrays"] + row["actors"] > row["draws"] or
                (row["glyphs"] and not row["hud"]) or
                row["hits"] + row["uploads"] < row["draws"] - row["colors"] or
                row["levels"] < row["uploads"] or
                row["samples"] != perf.SETTINGS["samples"]):
            raise ValueError(f"Incomplete Metal scene or texture mismatch at {row['update']}")
        if checkpoint == "pearl-slot2" and (not row["fast_quads"] or not row["static_draws"] or
                                             min(row["colors"], row["arrays"], row["hud"]) < 3):
            raise ValueError("Missing slot 2 particles, static materials, geometry or HUD")
        if checkpoint == "deck-combat" and not row["glyphs"]:
            raise ValueError("Missing deck text")
    if not any(row["actors"] for row in rows):
        raise ValueError("No independent skinning evidence")
    if not rows[0]["uploads"]:
        raise ValueError("No texture verification")
    return {row["update"]: row for row in rows}


def stream_sample(log, start, scene, checkpoint=None, *, history=False, length=90):
    rows = counters(log, "eagl-stream")
    if len(rows) != 1:
        raise ValueError("Missing or repeated continuous Metal verification")
    row = rows[0]
    if row["first"] != start or not start + length <= row["end"] <= start + length + (124 if history else 4):
        raise ValueError("Wrong continuous scene interval")
    if history and (row["end"] <= start + 94 or row["copies"] < 90 or
                    not 0 < row["blends"] < row["copies"] < row["completed"] or
                    row["restore"] != row["end"] + 3):
        raise ValueError("Did not observe a safe handoff after active motion blur")
    if (any(row[k] for k in ("failed", "failures", *SCENE_ERRORS)) or
            not row["begun"] == row["submitted"] == row["completed"] or
            row["fast_quads"] > row["quads"] or (checkpoint == "pearl-slot2" and not row["fast_quads"]) or
            row["completed"] < 2 or row["draws"] < row["completed"] or
            row["triangles"] < row["draws"] or not row["hits"] or not row["reused"] or
            not 0 <= row.get("paired", -1) <= min(row["completed"], row.get("views", -1)) or
            (row["paired"] and row["samples"] != 2) or
            row["over_budget"] > row["timed"] or row["timed"] > row["completed"] or
            row["peak_us"] > row["total_us"] or
            any(row[k] != scene[k] for k in ("width", "height", "samples"))):
        raise ValueError("Incomplete continuous Metal submission")
    return row


def pair_profile(log, stream, checkpoint=None):
    """Summarize forced midpoint + real GPU commands, never display FPS."""
    rows = counters(log, "eagl-profile")
    if not rows or len(rows) != stream["completed"] or len(rows) != stream["timed"]:
        raise ValueError("Incomplete offscreen timing")
    if any(set(row) != {"tick", "views", "gpu_us"} or row["views"] > 1 or
           not row["gpu_us"] for row in rows):
        raise ValueError("Invalid offscreen timing")
    ticks = [row["tick"] for row in rows]
    if (ticks[0] < stream["first"] or ticks[-1] > stream["end"] or
            any(b != a + 1 for a, b in pairwise(ticks)) or
            sum(row["gpu_us"] for row in rows) != stream["total_us"] or
            max(row["gpu_us"] for row in rows) != stream["peak_us"]):
        raise ValueError("Offscreen timing disagrees with the Metal stream")
    pairs = sorted(row["gpu_us"] for row in rows if row["views"])
    if rows[0]["views"] or not pairs or len(pairs) != stream["views"]:
        raise ValueError("Incorrect midpoint count in offscreen timing")
    # The slot 2 benchmark specifically exercises the shared particle pass.
    # Plain --views still checks the separate-pass fallback on other devices.
    if checkpoint == "pearl-slot2" and (len(pairs) != len(rows) - 1 or stream.get("paired") != len(pairs)):
        raise ValueError("Slot 2 did not share every offscreen pair")
    return dict(pairs=len(pairs), unpaired=len(rows) - 1 - len(pairs),
                warmup_us=rows[0]["gpu_us"], mean_us=round(sum(pairs) / len(pairs)),
                p95_us=pairs[(95 * len(pairs) - 1) // 100], peak_us=pairs[-1],
                above_30ms=sum(us > 30000 for us in pairs))


def scene_difference(reference, scene, row):
    """Measure the unfinished world pass separately from full-frame parity."""
    from PIL import Image, ImageChops, ImageStat

    with Image.open(scene) as a, Image.open(reference) as b:
        if a.size != b.size or a.size != (row["width"], row["height"]):
            raise ValueError("Scene size changed")
        a, b = a.convert("RGB"), b.convert("RGB")
    if a.getcolors(maxcolors=1) is not None:
        raise ValueError("Empty independent scene")
    diff = ImageChops.difference(a, b)
    return round(sum(ImageStat.Stat(diff).mean) / 3, 3)


def compare_scenes(root, scenes):
    # Measure both fixed offsets, even when the later image differs more.
    # These diagnostics never substitute for comparing matching game frames.
    for update, row in scenes.items():
        scene = root / "verify" / f"scene-{update}.png"
        row["mean_rgb_error"] = scene_difference(root / "off" / f"frame-{update}.png", scene, row)
        row["follow_up"] = update + 2
        row["follow_up_rgb_error"] = scene_difference(root / "off" / f"frame-{update + 2}.png", scene, row)


def compare_game(reference, candidate, *, same_process_history=True):
    if not reference or len(reference) != len(candidate):
        raise ValueError("Incomplete gameplay evidence")
    for a, b in zip(reference, candidate, strict=True):
        for key in ("update", "map", "level", "fov", "shots", "ammo", "pad", "timer"):
            # The input evidence mask accumulates since process start.
            # Compare it between the two restores and between full runs.
            if key == "pad" and not same_process_history:
                continue
            if a[key] != b[key]:
                raise ValueError(f"Changed {key} at update {a['update']}")


def saved_checkpoint(root, log, stream, direct):
    saves = counters(log, "eagl-save")
    if len(saves) != 1 or saves[0]["accepted"] != 1 or saves[0]["direct"] != int(direct):
        raise ValueError("Expected one accepted test save")
    row = saves[0]
    if not stream["first"] < row["tick"] <= row["after"] < stream["end"]:
        raise ValueError("Save outside scene submission")
    if direct:
        events = counters(log, "eagl-fifo")
        if ([event["begin"] for event in events] != [1, 0] or
                not events[0]["update"] < row["tick"] <= row["after"] < events[1]["update"]):
            raise ValueError("Save outside decoder bypass")
        deferred = counters(log, "eagl-defer")
        released = counters(log, "eagl-resume-save")
        if (len(deferred) != 1 or len(released) != 1 or
                deferred[0]["slot"] != 1 or released[0]["slot"] != 1 or
                not row["tick"] <= deferred[0]["tick"] < events[1]["update"] or
                released[0]["accepted"] != 1 or released[0]["tick"] <= stream["end"]):
            raise ValueError("Save was not deferred until after the reference handoff")
        row["written"] = released[0]["tick"]
    path = root / "StateSaves" / "GR8E69-slot-1.sav"
    if path.is_symlink() or not path.is_file() or path.stat().st_size < 1024:
        raise ValueError("Missing disposable slot")
    with path.open("rb") as state:
        header = state.read(16)
    if header[:6] != b"GR8E69" or header[12:16] != b"RSD1":
        raise ValueError("Invalid test save or wrong disc")
    return path, row


def restored_trace(log, saved, window):
    # A host job may run on either side of the next VI boundary.
    rows = counters(log, "scenario")
    if ("FIFO: Unknown Opcode" in log or log.count("[galaxypad-checkpoint] released_undo_bytes=") != 1 or
            not rows or not saved.get("written", saved["tick"]) <= rows[0]["update"] <=
            saved.get("written", saved["after"]) + 2 or
            counters(log, "eagl") or counters(log, "eagl-fifo")):
        raise ValueError("No reference restore at the saved update")
    return perf.records(log, "scenario", window)


def save_handoff(root, binary, digest, case, reference, runs):
    # Replay both generated states in fresh processes on the reference
    # renderer. Start comparisons after the original direct interval.
    first = case["start"] + 15 + 224
    window = dict(start=first, end=first + 100)
    expected = [r for r in reference if first <= r["update"] <= window["end"]]
    traces, saves = [], {}
    for name, log, stream in runs:
        state, saved = saved_checkpoint(root / name, log, stream, name == "direct")
        directory = root / ("restore-" + name)
        directory.mkdir()
        if perf.digest(binary) != digest:
            raise ValueError("Binary changed before state restore")
        env = dict(bench.switches(6), RISING_SUN_EAGL="off", RISING_SUN_OFFSCREEN="1",
                   RISING_SUN_CAPTURE_UPDATE=str(first))
        replay_log = perf.launch(case, directory, binary, state, extra_env=env)
        perf.smoke.check(replay_log, directory.rglob("enhanced-gameplay*.png"))
        trace = restored_trace(replay_log, saved, window)
        compare_game(expected, trace, same_process_history=False)
        traces.append(trace)
        saves[name] = saved
    compare_game(*traces)
    images = {}
    for tick in (first, first + 2, first + 60, first + 62):
        name = f"frame-{tick}.png"
        image = root / "restore-direct" / name
        images[tick] = compare_frame(root / "restore-verify" / name, image)
        if images[tick]["changed"]:
            raise ValueError(f"Restored images disagree at {tick}")
        if tick <= first + 2 and compare_frame(root / "off" / name, image)["changed"]:
            raise ValueError(f"Restored image differs from uninterrupted gameplay at {tick}")
    return dict(saves=saves, gameplay_updates=len(expected), frames=images)


def check_output(log, candidate):
    rows = counters(log, "eagl-output")
    events = counters(log, "eagl-fifo")
    if (len(rows) != 1 or [e["begin"] for e in events] != [1, 0] or
            not rows[0]["bursts"] or not rows[0]["finishes"] or
            any(rows[0].get(key) != candidate["completed"]
                for key in ("copies", "tokens", "outputs", "published", "registered")) or
            any(candidate[key] for key in ("lists", "primitives", "vertices", "bridged"))):
        raise ValueError("Incomplete decoder bypass or Metal output")
    return rows[0]


class DisplaySample(bench.Presentation):
    start: int
    end_exclusive: int
    composed: int
    unshown: int
    paired_updates: int


def display_sample(log: str, candidate, *, live: bool = False) -> DisplaySample:
    # The final VI callback drains the last completed copy. Include the
    # callback itself and require a full run of real frame observations.
    end = candidate["end"] + 1
    start = end - candidate["completed"]
    if start <= candidate["first"]:
        raise ValueError("Display timestamps precede the direct stream")
    data = bench.presentation(log, perf.Window(start=start, end=end))
    if (not data["presented_fps"] or data["missing_real"] or data["dropped"] or
            data["presented"] - data["middle"] != candidate["completed"]):
        raise ValueError("Incomplete on-screen presentation timestamps")
    # A drawable between two real frames must trace to a native Metal
    # submission for this update. Exclude bridge views around the handoff.
    screens = counters(log, "eagl-screen")
    if any(not {"update", "source", "views"} <= r.keys() for r in screens):
        raise ValueError("Incomplete native display copy")
    if live:
        # Automatic takeover can continue outside the measured window.
        screens = [r for r in screens if start <= r["update"] < end]
    offered = {r["update"]: r["views"] for r in screens}
    # A producer offers each source once. VI can lag by two updates, but
    # replaying an earlier source cannot count toward display coverage.
    sources = [r["source"] for r in sorted(screens, key=lambda r: r["update"])]
    submitted = candidate.get("views", 0)
    if (len(offered) != len(screens) or sum(offered.values()) > submitted or
            any(b <= a for a, b in pairwise(sources)) or
            submitted > 3 * candidate["completed"] or bool(submitted) != bool(candidate.get("moving")) or
            any(not start <= r["update"] < end or not 1 <= r["views"] <= 3 or
                not 0 <= r["update"] - r["source"] <= 2 for r in screens)):
        raise ValueError("Invalid native display copy")
    timestamps = counters(log, "shown")
    callbacks = [r for r in timestamps if start <= r["update"] < end]
    actual = {r["update"]: r["us"] for r in callbacks if not r["middle"]}
    if len({r["us"] for r in callbacks}) != len(callbacks):
        raise ValueError("Repeated display timestamp")
    if any(actual[t] <= actual[t - 1] for t in range(start + 1, end)):
        raise ValueError("Non-monotonic game frame timestamps")
    if live and any(r["middle"] and r["update"] == start for r in callbacks):
        # Live play may already be interpolating at the first observation.
        # Require its preceding real frame, without adding it to the FPS.
        before = [r["us"] for r in timestamps if r["update"] == start - 1 and not r["middle"]]
        if len(before) != 1 or not before[0]:
            raise ValueError("Missing live presentation anchor")
        actual[start - 1] = before[0]
    shown = {}
    for r in callbacks:
        tick = r["update"]
        if r["middle"]:
            shown[tick] = shown.get(tick, 0) + 1
            if (tick - 1 not in actual or shown[tick] > offered.get(tick, 0) or
                    not actual[tick-1] < r["us"] < actual[tick]):
                raise ValueError("Unpaired intermediate display timestamp")
    return DisplaySample(**data, start=start, end_exclusive=end, composed=sum(offered.values()),
                         unshown=submitted - data["middle"], paired_updates=len(shown))


def sustained_display(log, case, direct):
    # Include every measured update, after pipeline creation and pose warmup.
    # Count distinct producer ticks so several extras on one update can never
    # compensate for a missing pair elsewhere.
    start, end = case["start"], case["end"] + 1
    if direct["start"] > start or direct["end_exclusive"] < end:
        raise ValueError("Direct output did not span the gameplay window")
    return display_gaps(log, start, end)


class DisplayGaps(bench.Presentation):
    unpaired: int
    composed_unshown: int
    longest_display_gap: dict[str, int | None] | None
    longest_unpaired: dict[str, int] | None


def display_gaps(log: str, start: int, end: int) -> DisplayGaps:
    """Locate stalls even if zero timestamps invalidate the display run."""
    data = bench.presentation(log, perf.Window(start=start, end=end))
    shown = sorted((r["us"], r["update"], r["middle"]) for r in counters(log, "shown")
                   if start <= r.get("update", -1) < end and r.get("us") and r.get("middle") in (0, 1))
    paired = {tick for _, tick, middle in shown if middle}
    composed = {r["update"] for r in counters(log, "eagl-screen")
                if start <= r.get("update", -1) < end and r.get("views")}
    # Callbacks can arrive out of order. Identify both sides of the worst
    # gap and the host interval at its end without assuming a GPU stall.
    gap = None
    if len(shown) >= 2:
        a, b = max(pairwise(shown), key=lambda pair: pair[1][0] - pair[0][0])
        timing = next((r for r in counters(log, "timing") if r.get("update") == b[1]), {})
        gap = dict(
            us=b[0] - a[0], previous=a[1], previous_middle=bool(a[2]),
            update=b[1], middle=bool(b[2]), wall_us=timing.get("wall"), cpu_us=timing.get("cpu"))

    return DisplayGaps(**data, unpaired=end - start - len(paired), composed_unshown=len(composed - paired),
                       longest_display_gap=gap, longest_unpaired=longest_gap(paired, start, end))


def longest_gap(paired, start, end):
    """Earliest longest run at game cadence, with inclusive update IDs."""
    longest = None
    first = start
    for tick in [*sorted(paired), end]:
        length = tick - first
        if length and (not longest or length > longest["updates"]):
            longest = dict(first=first, last=tick - 1, updates=length)
        first = tick + 1
    return longest


def sustained_failures(data):
    failures = []
    if data["missing_real"] or data["unpaired"] or data["dropped"]:
        failures.append("incomplete native pairs")
    if (data["presented_fps"] or 0) < 59.4:
        failures.append("below 99% of 60 displayed FPS")
    if not data["gap_max_ms"] or data["gap_max_ms"] > 25:
        failures.append("display interval over 25 ms")
    return failures


def check_presentation(log, case, result, sustain, *, live=False):
    # A failed drawable can invalidate the entire test. Preserve the
    # independently confirmed transport, timing and gameplay counters and
    # report the raw observations separately from any validated display run.
    failures = perf.failures(result["metrics"])
    try:
        result["display"] = display_sample(log, result["stream"], live=live)
        if sustain:
            result["sustained"] = sustained_display(log, case, result["display"])
            failures.extend(sustained_failures(result["sustained"]))
    except ValueError as exc:
        failures.append(str(exc))
        stream = result["stream"]
        end = stream["end"] + 1
        result["unverified_display"] = display_gaps(log, end - stream["completed"], end)
    if failures:
        result["error"] = ", ".join(failures)


def intermediate_frames(root, first, candidate):
    # Offscreen verification renders a midpoint even above the display
    # budget. A distinct image is necessary, but does not prove motion quality.
    if not 2 <= candidate["views"] < candidate["completed"] or not candidate["moving"]:
        raise ValueError("Missing native motion evidence")
    checks = {}
    for offset in (153, 194):
        tick = first + offset
        middle = root / "direct" / f"middle-{tick}.png"
        changes = [compare_frame(middle, root / "direct" / f"output-{i}.png")["changed"]
                   for i in (tick - 1, tick)]
        if not all(changes):
            raise ValueError(f"Repeated endpoint at update {tick}")
        checks[tick] = dict(from_previous=changes[0], from_current=changes[1])
    return checks


def output_frames(root, first, candidate, reference="off", *, offsets=(153, 194)):
    # The transport must preserve every RGB byte. The independent shading
    # comparison against the game is a separate measurement.
    checks = {}
    for offset in offsets:
        tick = first + offset
        frame = f"frame-{tick}.png"
        image = root / "direct" / frame
        check = compare_frame(root / "direct" / f"output-{tick}.png", image)
        if check["changed"]:
            raise ValueError(f"Metal output changed in transit at update {tick}")
        checks[tick] = dict(check, mean_rgb_error=scene_difference(root / reference / frame, image, candidate))
    return checks


def check_isolation(control, isolated, resolved, *, direct=False):
    if (not control["levels"] or control["comparisons"] != control["levels"] or
            not isolated["levels"] or isolated["comparisons"] or
            control["isolated"] or not control["bridged"] or control["lists"] or control["primitives"] or
            control["vertices"] or isolated["isolated"] != 1 or isolated["bridged"] or
            (not direct and (not isolated["lists"] or not isolated["primitives"])) or
            isolated["vertices"] < isolated["lists"] or resolved["changed"]):
        raise ValueError("Reference geometry isolation or final Metal resolve failed")
    for field in ("first", "end", "completed", "draws", "triangles", "actors", "hud",
                  "quads", "fast_quads", "copies", "blends", "levels"):
        if control[field] != isolated[field]:
            raise ValueError(f"Changed Metal {field} during isolation")


def blur_handoff(launch, root, case, direct=False, views=False):
    # The deck-combat state starts under an active explosion. Cover 90
    # consecutive blur copies, then run through the release of the effect.
    start = case["start"] - 50
    surface = dict(width=2389, height=1344, samples=2)
    streams = []
    traces = []
    path = "direct" if direct else "isolated"
    for name, switch in (("verify", "control"), (path, "views" if views else path)):
        log, trace, stats = launch(name, "verify", switch, start - 130)
        draw_sample(log, stats)
        traces.append(trace)
        streams.append(stream_sample(log, start, surface, history=True))
    resolved = compare_frame(root / "verify" / "resolved.png", root / path / "resolved.png")
    check_isolation(streams[0], streams[1], resolved, direct=direct)
    output = {}
    if direct:
        output = dict(transport=check_output(log, streams[1]),
                      presentation=output_frames(root, start - 130, streams[1], "verify"))
    if views:
        output["intermediate"] = intermediate_frames(root, start - 130, streams[1])
    restore = streams[0]["restore"]
    # Schedule the original game at exactly the same updates, without
    # using the reference path's stale texture as an input to Metal.
    _, reference, _ = launch("off", "off", None, restore)
    for trace in traces:
        compare_game(reference, trace)
    frames = {}
    for tick in (restore, restore + 2):
        name = f"frame-{tick}.png"
        for source in ("verify", path):
            frames[f"{source}-{tick}"] = compare_frame(root / "off" / name, root / source / name)
    return dict(stream=streams[0], isolated=streams[1], resolved=resolved,
                gameplay_updates=len(reference), frames=frames, **output)


def scanout_sample(log, start, end):
    """Match the last VI request before each composition to its native allocation."""
    issued, selected = {}, set()
    previous_serial = 0
    request = None
    recycled = 0
    for line in log.splitlines():
        if line.startswith("[eagl-frame] "):
            frame, = counters(line, "eagl-frame")
            issued[frame["update"]] = frame
        elif line.startswith("[eagl-vi] "):
            request, = counters(line, "eagl-vi")
        elif line.startswith("[eagl-compose] "):
            row, = counters(line, "eagl-compose")
            if start <= row["update"] < end:
                frame = issued.get(row["source"])
                if (not frame or frame.get("recycled") not in (0, 1) or "id" not in frame or
                        frame["id"] in selected or not request or request.get("native") != 1 or
                        request.get("id") != frame["id"] or request.get("source") != row["source"] or
                        request.get("update") != row["update"] or request.get("width") != 640 or
                        request.get("height") != 448 or request.get("stride") != 1280):
                    raise ValueError("Missing native VI selection or mismatched frame")
                serial = frame.get("serial", 0)
                if (frame.get("target") != 0 or frame.get("fb") != 0 or serial <= previous_serial or
                        request.get("serial") != serial or row.get("serial") != serial):
                    raise ValueError("Reference render target or mismatched Metal publication")
                previous_serial = serial
                selected.add(frame["id"])
                recycled += frame["recycled"]
            request = None  # a repeated field can request the same frame again
    if len(selected) != end - start or (len(selected) >= 10 and recycled * 10 < len(selected) * 9):
        raise ValueError("Incomplete native scanout or excessive allocation after warmup")
    return recycled


def view_coverage(rows, start, end):
    """Count updates that produced at least one extra view, independent of display timing."""
    paired = {r["update"] for r in rows if start <= r["update"] < end and r["views"]}
    return dict(updates=end - start, paired=len(paired), longest_without_extra=longest_gap(paired, start, end))


def check_motion(log, stream, mode):
    """Distinguish the immediate drawable, single-view worker and interpolated paths."""
    start = stream["end"] + 1 - stream["completed"]
    end = stream["end"] + 1
    def window(tag):
        return [r for r in counters(log, tag) if start <= r["update"] < end]
    dispatched = [r["update"] for r in window("eagl-dispatch")]
    if dispatched != ([] if mode == "off" else list(range(start, end))):
        raise ValueError("Wrong display worker for selected motion setting")
    views = [r["views"] for r in window("eagl-compose")]
    if mode in ("off", "independent") and any(views):
        raise ValueError("Unexpected interpolation with single-view motion")
    if mode == "smooth" and (not any(views) or max(views) > 1):
        raise ValueError("60 FPS mode needs one midpoint on eligible updates")


def screen_sample(log, stream, capture_ticks=()):
    """Verify VI source identity and all final surfaces, independently of drawable timing."""
    end = stream["end"] + 1
    start = end - stream["completed"]
    rows = [r for r in counters(log, "eagl-compose") if start <= r["update"] < end]
    if [r["update"] for r in rows] != list(range(start, end)):
        raise ValueError("Missing or repeated native screen composition")
    if (any(not 0 <= r["update"] - r["source"] <= 2 or r["views"] > 3 or
            min(r["width"], r["height"]) <= 0 for r in rows) or
            any(b["source"] <= a["source"] for a, b in pairwise(rows))):
        raise ValueError("Stale or invalid native screen composition")
    recycled = scanout_sample(log, start, end)
    # Require the layout that actually went to the Metal worker. Only a
    # requested capture may also invoke the reference presenter.
    layouts = [r for r in counters(log, "eagl-layout") if start <= r["update"] < end]
    if len(layouts) != len(rows):
        raise ValueError("Missing native layout")
    for r, layout in zip(rows, layouts, strict=True):
        perf.smoke.check_layout(layout)
        if ((layout["mode"], layout["samples"], layout["compared"]) != (2, 2, r.get("checked")) or
                any(layout[k] != r[k] for k in ("update", "views", "width", "height"))):
            raise ValueError("Native layout differs from the requested screen")
    # A composition alone does not establish that the independent command
    # buffer was committed. Require one matching submit per frame, in order.
    actions = [(tag, r["update"], r["views"]) for line in log.splitlines()
               for tag in ("eagl-compose", "eagl-layout", "eagl-submit") if line.startswith(f"[{tag}] ")
               for r in counters(line, tag) if start <= r["update"] < end]
    if actions != [(tag, r["update"], r["views"]) for r in rows
                   for tag in ("eagl-compose", "eagl-layout", "eagl-submit")]:
        raise ValueError("Missing or mismatched native screen submission")
    if any(r.get("checked") != int(r["update"] in capture_ticks) or
           "ui" not in r or r["ui"] % 3 for r in rows):
        raise ValueError("Unexpected reference screen replay or invalid overlay")
    # The VI can consume a previously registered frame. Compare view counts
    # to the producer of that particular texture, not to the latest frame.
    frames = counters(log, "eagl-play")
    counts = {b["update"]: b["views"] - a["views"] for a, b in pairwise(frames)
              if b["update"] == a["update"] + 1}
    if any(counts.get(r["source"]) != r["views"] for r in rows):
        raise ValueError("Native screen lost or duplicated a view")
    expected = {(r["update"], i): (r["width"], r["height"]) for r in rows
                if r["update"] in capture_ticks for i in range(r["views"] + 1)}
    checks = counters(log, "eagl-pixels")
    if (len(expected) != len(checks) or
            any((t, 0) not in expected for t in capture_ticks) or
            {(r["update"], r["view"]): (r["width"], r["height"]) for r in checks} != expected or
            any(r["changed"] != 0 for r in checks)):
        raise ValueError("Missing or different final screen pixels")
    # Keep the leading frame for source and timing validation but exclude
    # it from coverage so the denominator matches the gameplay comparison.
    return dict(real=len(rows), extra=sum(r["views"] for r in rows), recycled=recycled,
                coverage=view_coverage(rows, start + 1, end),
                native_only=sum(not r["checked"] for r in rows),
                ui_frames=sum(bool(r["ui"]) for r in rows),
                compared_ui=sum(r["views"] + 1 for r in rows if r["ui"] and r["checked"]),
                checked=len(checks), pixels=sum(w*h for w, h in expected.values()))


def framebuffer_sample(control, log, case):
    """Match reference copies with the next display, including a write before start."""
    start, end = case["start"], case["end"]
    ticks = list(range(start - 1, end + 1))

    def inside(row):
        return start - 1 <= row["update"] <= end

    for trace in (control, log):
        if counters(trace, "eagl-mmu") != [dict(enabled=1)]:
            raise ValueError("Missing guest framebuffer access monitor")
        if any(inside(r) for r in counters(trace, "eagl-access")):
            raise ValueError("Unexpected guest framebuffer access")
    if any(inside(r) for r in counters(log, "eagl-copy")):
        raise ValueError("Direct play used a reference framebuffer copy")

    # The RGB565 texture uses a four-row tile stride. XFB uses a linear
    # stride. Both copies read the full source before any downsampling.
    def check(row, display):
        fmt, half, stride, size = (15, 0, 1280, 640 * 448 * 2) if display else (4, 1, 2560, 320 * 224 * 2)
        required = dict(xfb=int(display), fmt=fmt, half=half, width=640, height=448, stride=stride,
                        ram=0, vram=1, depth=0, access=0)
        if (any(row.get(k) != v for k, v in required.items()) or row.get("addr", 0) % 32 or
                not 0 < row.get("addr", 0) <= 0x1800000 - size):
            raise ValueError(f"Unsupported framebuffer copy at {row['update']}")

    frames, pending = [], []
    for row in counters(control, "eagl-copy"):
        if not inside(row):
            continue
        if row["xfb"]:
            check(row, True)
            frames.append((row, pending))
            pending = []
        elif frames:
            check(row, False)
            pending.append(row)
    native = [r for r in counters(log, "eagl-play") if inside(r)]
    if [r["update"] for r, _ in frames] != ticks or [r["update"] for r in native] != ticks:
        raise ValueError("Incomplete framebuffer publications")
    history, blends = [], []
    for (display, copies), (prev, cur) in zip(frames[1:], pairwise(native), strict=True):
        tick = display["update"]
        if display["addr"] != cur.get("xfb"):
            raise ValueError(f"Wrong display destination at {tick}")
        if len(copies) > 1 or (copies and copies[0]["update"] not in (tick - 1, tick)):
            raise ValueError(f"Unexpected history copy order at {tick}")
        address = copies[0]["addr"] if copies else 0
        # A fresh target has no prior image to blend. The leading frame
        # distinguishes it from an effect already running at window start.
        blend = bool(address and address == prev.get("history"))
        required = dict(requests=len(copies), copies=len(copies), blends=int(blend))
        if ("history" not in prev or cur.get("history") != address or
                any(k not in prev or k not in cur or cur[k] - prev[k] != n for k, n in required.items())):
            raise ValueError(f"History address, request, copy or blend mismatch at {tick}")
        if copies:
            history.append(tick)
        if blend:
            blends.append(tick)
    # A pair of empty traces must not pass the standard deck window.
    if case.get("name") == "deck-combat":
        expected = [t for t in ticks[1:] if 2140 <= t <= 2196]
        if any([t for t in observed if 2140 <= t <= 2490] != expected for observed in (history, blends)):
            raise ValueError("Missing or shifted deck history interval")
    return dict(displays=len(ticks) - 1, history=len(history), blends=len(blends))


def play_sample(log, case, *, packets=False):
    """Require uninterrupted native output including the update before the window."""
    events = counters(log, "eagl-live")
    # The VI widens 1920 x 1344 to the 2389 x 1344 screenshot at 3x.
    scale = case.get("settings", {}).get("scale", perf.SETTINGS["scale"])
    surface = (640 * scale, 448 * scale, perf.SETTINGS["samples"])
    if (len(events) != 1 or events[0]["begin"] != 1 or events[0]["checked"] < 2 or
            (events[0]["width"], events[0]["height"], events[0]["samples"]) != surface):
        raise ValueError("Missing qualification or reference fallback during direct play")
    start, end = case["start"] - 1, case["end"]
    rows = [r for r in counters(log, "eagl-play") if start - 1 <= r["update"] <= end]
    if [r["update"] for r in rows] != list(range(start - 1, end + 1)) or events[0]["update"] >= start:
        raise ValueError("Direct play did not cover the checkpoint")
    if any(r["errors"] or r["bridged"] or not r["submitted"] or
           r["submitted"] != r["registered"] for r in rows):
        raise ValueError("Direct play missed draws or used the reference renderer")
    if any(b["submitted"] != a["submitted"] + 1 or b["draws"] <= a["draws"] or
           not 0 <= b["views"] - a["views"] <= 3 or b["moving"] < a["moving"] or
           bool(b["moving"] - a["moving"]) != bool(b["views"] - a["views"])
           for a, b in pairwise(rows)):
        raise ValueError("Discontinuous direct submission")
    if any("bursts" not in r or "batched" not in r or not 0 <= r["batched"] < r["bursts"]
           for r in rows) or any(not 0 <= b["batched"] - a["batched"] < b["bursts"] - a["bursts"]
                                for a, b in pairwise(rows)):
        raise ValueError("Missing or discontinuous skipped FIFO traffic")
    checked = {key: rows[-1][key] - rows[0][key] for key in ("bursts", "batched")}
    if not checked["batched"]:
        raise ValueError("No batched FIFO traffic in checkpoint")
    if packets:
        if (any(r.get("packet_errors") != 0 or r.get("packets") != r.get("quads") or
                "quads" not in r for r in rows) or
                any(b["quads"] < a["quads"] for a, b in pairwise(rows))):
            raise ValueError("Missing or altered particle packets")
        checked["packets"] = rows[-1]["packets"] - rows[0]["packets"]
        # Recompilation can emit a site more than once. A missing hook
        # would otherwise return the same bytes via the original MMU.
        stores = {r["pc"]: r["width"] for r in counters(log, "eagl-store")}
        checked["store_sites"] = len(stores)
        if case.get("name") == "pearl-slot2":
            if not checked["packets"]:
                raise ValueError("No particle packets in slot 2")
            if (sorted(stores.values()) != [1] * 16 + [4] * 20 or
                    any(pc % 4 or not 0x80060EB0 <= pc <= 0x80060FF8 for pc in stores)):
                raise ValueError("Incomplete particle store compilation in slot 2")
    return dict(first=events[0]["update"], end=end, completed=len(rows) - 1, **checked,
                registered=rows[-1]["registered"] - rows[0]["registered"],
                draws=rows[-1]["draws"] - rows[0]["draws"],
                views=rows[-1]["views"] - rows[0]["views"],
                moving=rows[-1]["moving"] - rows[0]["moving"])


class Stage(IntEnum):
    # Each level includes all earlier checks.
    SINGLE = 0
    CONTINUOUS = 1
    ISOLATED = 2
    DIRECT = 3
    VIEWS = 4
    PROFILE_PAIRS = 5


class Interval(NamedTuple):
    mode: Literal["verify", "native"]
    stage: Stage
    handoff: Literal["save", "blur"] | None


class Play(NamedTuple):
    motion: str
    images: bool
    present: bool
    sustain: bool


class Present(NamedTuple):
    sustain: bool


def replay(binary: Path, digest: str, root: Path, case: perf.Checkpoint, plan: Interval | Play | Present):
    case = {**case, "settings": dict(case["settings"], budget=perf.smoke.PERFORMANCE_CPU)}
    state = perf.LIBRARY / (case["sha256"] + ".sav")
    first = case["start"] + 15

    save_test = isinstance(plan, Interval) and plan.handoff == "save"

    def launch(name: str, setting: str, stream: str | None = None, at: int = first):
        if perf.digest(binary) != digest or perf.digest(state) != case["sha256"]:
            raise ValueError("Binary or checkpoint changed")
        directory = root / name
        directory.mkdir(parents=True)
        env = dict(bench.switches(6), RISING_SUN_EAGL=setting, RISING_SUN_OFFSCREEN="1",
                   RISING_SUN_CAPTURE_UPDATE=str(at))
        if isinstance(plan, Play):
            env["RISING_SUN_PRESENTATION"] = str(MOTION.index(plan.motion))
            if not plan.images:
                del env["RISING_SUN_CAPTURE_UPDATE"]
        if stream:
            env["RISING_SUN_EAGL_STREAM"] = stream
        if save_test and stream in ("control", "direct"):
            env["RISING_SUN_EAGL_SAVE_TEST"] = "1"
        if stream == "views" and isinstance(plan, Interval) and plan.stage == Stage.PROFILE_PAIRS:
            env["RISING_SUN_EAGL_PROFILE_PAIRS"] = "1"
        if stream == "present" or (isinstance(plan, Play) and plan.present and setting == "direct"):
            del env["RISING_SUN_OFFSCREEN"]
            if isinstance(plan, Present) and plan.sustain:
                env["RISING_SUN_EAGL_UNTIL"] = str(case["end"])
        log = perf.launch(case, directory, binary, state, extra_env=env)
        perf.smoke.check(log, directory.rglob("enhanced-gameplay*.png"))
        perf.measure(log, case)  # confirm scene, settings and input
        # In a sustained run there must be zero bridge draws in the test
        # window. Check the native stream and every transfer below instead.
        live = isinstance(plan, Play) or (isinstance(plan, Present) and plan.sustain and stream == "present")
        counts = {} if live else samples(log, setting, case)
        return log, perf.records(log, "scenario", case), counts

    if isinstance(plan, Play):
        control, reference, _ = launch("off", "off")
        log, trace, _ = launch("play", "direct")
        compare_game(reference, trace)
        if any(counters(control, tag) for tag in ("eagl-play", "eagl-live", "eagl-frame", "eagl-vi",
                                                  "eagl-compose", "eagl-layout", "eagl-submit", "eagl-pixels")):
            raise ValueError("Direct play active during reference run")
        frames = {}
        ticks = [first + d for d in (0, 2, 60, 62, 120, 122)] if plan.images else []
        stream = play_sample(log, case, packets=plan.images)
        result = dict(gameplay_updates=len(trace), stream=stream, frames=frames,
                      framebuffer=framebuffer_sample(control, log, case), screen=screen_sample(log, stream, ticks))
        if plan.motion != "native":
            check_motion(log, stream, plan.motion)
        if not plan.images:
            result = {**result, "metrics": perf.measure(log, case)}
        if plan.present:
            check_presentation(log, case, result, plan.sustain, live=True)
        for tick in ticks:
            name = f"frame-{tick}.png"
            a, b = root / "off" / name, root / "play" / name
            frames[tick] = compare_frame(a, b, scene_size=(2389, 1344))
        return result
    if isinstance(plan, Present):
        sustain = plan.sustain
        # A separate on-screen experiment. The reference replay remains
        # offscreen and checks gameplay. Use --direct for visual comparisons.
        _, reference, _ = launch("off", "off")
        if sustain and case["start"] <= 16:
            raise ValueError("Sustained playback needs 16 warmup updates")
        at = case["start"] - 16 if sustain else first
        start = at + (8 if sustain else 130)
        length = case["end"] - start + 1 if sustain else 90
        log, trace, counts = launch("present", "native", "present", at)
        compare_game(reference, trace)
        if not sustain:
            draw_sample(log, counts)
        size = dict(width=2389, height=1344, samples=2)
        candidate = stream_sample(log, start, size, case["name"], length=length)
        if counters(log, "eagl-display") != [dict(prepared=1, update=start)]:
            raise ValueError("Display pipeline preparation was not observed")
        metrics = perf.measure(log, case)
        result = dict(gameplay_updates=len(trace), frames={}, stream=candidate, metrics=metrics,
                      transport=check_output(log, candidate))
        check_presentation(log, case, result, sustain)
        return result

    mode = plan.mode
    direct = plan.stage >= Stage.DIRECT
    views = plan.stage >= Stage.VIEWS
    if plan.handoff == "blur":
        return blur_handoff(launch, root, case, direct, views)

    # The control and isolated streams use the same settings, including
    # screenshot requests. Off is the original gameplay and picture oracle.
    control = "control" if plan.stage >= Stage.ISOLATED else None
    _, reference, _ = launch("off", "off", control)
    log, trace, stats = launch(mode, mode, control or ("1" if plan.stage >= Stage.CONTINUOUS else None))
    compare_game(reference, trace)
    frames = {}
    requests = (first, first + 60, first + 120)
    for tick in requests:
        for update in (tick, tick + 2):
            name = f"frame-{update}.png"
            frames[update] = compare_frame(root / "off" / name, root / mode / name)
    draws = draw_sample(log, stats)
    result = dict(stats=stats, draw_state=draws, gameplay_updates=len(reference), frames=frames,
                  reference_transforms=stats["submitted"] - draws["transforms"])
    if mode != "verify":
        return result
    scenes = scene_samples(log, requests, case["name"])
    compare_scenes(root, scenes)
    result = {**result, "world_only": scenes}
    length = 33 if save_test else 90
    if plan.stage == Stage.SINGLE:
        return result
    result["stream"] = stream_sample(log, first + 130, scenes[first], case["name"], length=length)
    if plan.stage == Stage.CONTINUOUS:
        return result

    path = "direct" if direct else "isolated"
    other, trace, counts = launch(path, "verify", "views" if views else path)
    compare_game(reference, trace)
    draw_sample(other, counts)
    scene_samples(other, requests, case["name"])
    candidate = stream_sample(other, first + 130, scenes[first], case["name"], length=length)
    resolved = compare_frame(root / mode / "resolved.png", root / path / "resolved.png")
    result.update(isolated=candidate, resolved=resolved)
    check_isolation(result["stream"], candidate, resolved, direct=direct)
    if direct:
        result["transport"] = check_output(other, candidate)
        presented = output_frames(root, first, candidate, offsets=(153,) if save_test else (153, 194))
        result["presentation"] = presented
        if save_test:
            runs = [("verify", log, result["stream"]), ("direct", other, candidate)]
            result = {**result, "save_handoff": save_handoff(root, binary, digest, case, reference, runs)}
        if views:
            result["intermediate"] = intermediate_frames(root, first, candidate)
            if plan.stage == Stage.PROFILE_PAIRS:
                result["gpu_pairs"] = pair_profile(other, candidate, case["name"])
        for tick in presented:
            name = f"frame-{tick}.png"
            frames[tick] = compare_frame(root / "off" / name, root / mode / name)
    for tick in (first + 224, first + 226):
        name = f"frame-{tick}.png"
        for source in (mode, path):
            frames[f"{source}-{tick}"] = compare_frame(root / "off" / name, root / source / name)
    return result


def compare_native(baseline, current, result):
    """Check an optimization against an earlier successful native replay.

    The original game images cannot serve as an exact oracle for the
    independent renderer yet. Compare the same ticks across builds as well.
    """
    report = json.loads((baseline / "report.json").read_text())
    previous = report["results"][current.name]
    views = "intermediate" in result
    if (not report["direct"] or report["present"] or "error" in previous or
            report["views"] != views or report["blur_handoff"] != ("world_only" not in result)):
        raise ValueError("Need a passing native baseline with the same replay options")
    before, after = previous["isolated"], result["isolated"]
    if any(before[k] != after[k] for k in ("first", "end", "completed", "views")):
        raise ValueError("Native replay interval or view count changed")
    names = ["resolved.png"]
    for group, prefix in (("world_only", "scene"), ("presentation", "output"),
                          ("intermediate", "middle")):
        ticks = sorted(map(int, result.get(group, {})))
        if ticks != sorted(map(int, previous.get(group, {}))):
            raise ValueError(f"Changed native {group} capture updates")
        for tick in ticks:
            names.append(f"{prefix}-{tick}.png")
            if prefix == "middle":
                names.append(f"output-{tick-1}.png")
    if not result.get("presentation") or (views and not result.get("intermediate")):
        raise ValueError("No native image pairs")
    return {name: compare_frame(baseline / current.name / "direct" / name, current / "direct" / name)
            for name in names}


def rgb_failures(frames, strict):
    # A strict comparison rejects every changed pixel. The normal maximum
    # is a single quantization step on at most 0.001% of pixels.
    return [tick for tick, frame in frames.items()
            if frame["maximum"] > (0 if strict else 1) or frame["changed"] * 100000 > frame["pixels"]]


def replay_plan(args: argparse.Namespace) -> Interval | Play | Present:
    """Resolve the cumulative probe switches once, including the fields saved in the report."""
    requested = {
        Stage.CONTINUOUS: args.continuous,
        Stage.ISOLATED: args.isolated or args.blur_handoff,
        Stage.DIRECT: args.direct or args.save_handoff,
        Stage.VIEWS: args.views,
        Stage.PROFILE_PAIRS: args.profile_pairs,
    }
    stage = max((s for s, enabled in requested.items() if enabled), default=Stage.SINGLE)
    args.present = args.present or args.sustain
    args.views = stage >= Stage.VIEWS
    args.direct = stage >= Stage.DIRECT
    args.isolated = stage >= Stage.ISOLATED
    args.continuous = stage >= Stage.CONTINUOUS
    if args.motion != "native" and (not args.play or args.strict or args.sustain):
        raise ValueError("Other motion settings require --play without --strict or --sustain")
    if args.native_baseline and not args.direct:
        raise ValueError("--native-baseline needs --direct or --views")
    if (args.play or args.present) and (args.mode != "verify" or args.continuous):
        raise ValueError("--play and --present are separate from interval probes")
    if args.present and args.strict:
        raise ValueError("--present cannot perform strict image comparisons")
    if args.play:
        return Play(args.motion, args.strict, args.present, args.sustain)
    if args.present:
        return Present(args.sustain)
    if args.continuous and args.mode != "verify":
        raise ValueError("Continuous and isolated replays require --mode verify")
    if args.save_handoff and (args.views or args.blur_handoff):
        raise ValueError("--save-handoff needs the standard deck-combat --direct interval")
    if args.profile_pairs and args.blur_handoff:
        raise ValueError("--profile-pairs requires the standard view window")
    handoff = "save" if args.save_handoff else "blur" if args.blur_handoff else None
    if handoff:
        if args.names and args.names != ["deck-combat"]:
            raise ValueError("Handoff probes require the deck-combat checkpoint")
        args.names = ["deck-combat"]
    return Interval(args.mode, stage, handoff)


def arguments() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="Default to one checkpoint per campaign mission")
    parser.add_argument("--binary", type=Path, default=perf.BINARY)
    parser.add_argument("--mode", choices=("native", "verify"), default="verify")
    parser.add_argument("--strict", action="store_true", help="Require byte-identical RGB")
    parser.add_argument("--play", action="store_true",
                        help="Exercise automatic direct play for the full checkpoint, without a capture trigger")
    parser.add_argument("--motion", choices=MOTION, default="native",
                        help="Check another Smooth Motion setting with --play, without strict captures")
    parser.add_argument("--continuous", action="store_true",
                        help="Verify 90 more updates with private Metal targets and no image readback")
    parser.add_argument("--isolated", action="store_true",
                        help="Compare continuous submission with and without reference geometry and check restoration")
    parser.add_argument("--direct", action="store_true",
                        help="Skip GX decoding and compare the resolved image with offscreen game output")
    parser.add_argument("--views", action="store_true",
                        help="Compare native midpoints with both endpoints offscreen, including --direct")
    parser.add_argument("--save-handoff", action="store_true",
                        help="Save during control and direct deck replays, then compare reference restores")
    parser.add_argument("--profile-pairs", action="store_true",
                        help="Run --views with offscreen GPU timings; slot 2 requires shared pairs")
    parser.add_argument("--native-baseline", type=Path,
                        help="Require exact native RGB against an earlier --direct or --views directory")
    parser.add_argument("--sustain", action="store_true",
                        help="Require direct output and sustained 60 Hz throughout the checkpoint")
    parser.add_argument("--present", action="store_true",
                        help="Open a test window and measure direct Metal presentation without image comparisons")
    parser.add_argument("--blur-handoff", action="store_true",
                        help="Verify switching back after the deck-combat explosion's motion blur ends")
    return parser


def main() -> int:
    parser = arguments()
    args = parser.parse_args()
    try:
        plan = replay_plan(args)
        from PIL import Image  # noqa: F401
        digest = perf.digest(args.binary)
        cases = perf.library(perf.LIBRARY, args.names or CAMPAIGN)
    except (OSError, ValueError, ImportError) as exc:
        parser.error(str(exc))
    root = Path(tempfile.mkdtemp(dir=perf.BUILD, prefix="verify-eagl-"))
    print("Local replays", root, flush=True)
    results = {}
    for case in cases:
        name = case["name"]
        try:
            result = replay(args.binary, digest, root / name, case, plan)
            failures = rgb_failures(result["frames"], args.strict)
            if args.native_baseline:
                comparison = compare_native(args.native_baseline, root / name, result)
                result = {**result, "native_comparison": comparison}
                failures.extend(rgb_failures(comparison, True))
            if failures:
                result = {**result, "error": "RGB differences at updates or images " + ", ".join(map(str, failures))}
        except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
            result = dict(error=str(exc))
        results[name] = result
        print(name, result, flush=True)
        report = dict(binary_sha256=digest, mode=args.mode, strict=args.strict,
                      continuous=args.continuous, isolated=args.isolated,
                      direct=args.direct, present=args.present, views=args.views, sustain=args.sustain,
                      blur_handoff=args.blur_handoff, profile_pairs=args.profile_pairs,
                      save_handoff=args.save_handoff, play=args.play, motion=args.motion, results=results)
        (root / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    return int(any("error" in row for row in results.values()))


if __name__ == "__main__":
    raise SystemExit(main())
