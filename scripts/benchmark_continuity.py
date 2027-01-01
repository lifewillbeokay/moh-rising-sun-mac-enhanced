#!/usr/bin/env python3
"""Compare two muted Enhanced builds on identical Adaptive campaign replays."""

import argparse
import json
import math
import statistics
import subprocess
import tempfile
from collections import Counter, defaultdict
from itertools import pairwise
from pathlib import Path
from typing import TypedDict

if __package__:
    from . import benchmark_enhancements as bench
    from . import campaign
    from . import performance as perf
    from . import verify_eagl as eagl
else:
    import benchmark_enhancements as bench
    import campaign
    import performance as perf
    import verify_eagl as eagl


MISSIONS = ("deck-combat", "boat", "fall", "midnight", "pistol", "singapore", "gold", "kwai", "carrier")
METRICS = ("fps", "updates", "speed", "cpu_mean", "cpu_p95", "wall_p95", "wall_p99",
           "gaps50", "gaps100", "late_updates", "underruns")


class Options(TypedDict, total=False):
    bodies: bool
    short_queue: bool


class Plan(Options):
    version: int
    cases: list[perf.Checkpoint]
    order: str
    switches: dict[str, str]
    binary_sha256: dict[str, str]


class Comparison(TypedDict):
    order: str
    complete: bool
    errors: list[str]


class Observation(TypedDict, total=False):
    queue: dict[str, int]
    bodies: dict[str, int]
    log_sha256: str


class Run(Observation):
    metrics: dict[str, float]
    renderer: dict[str, int | dict[str, int]]
    display: dict[str, float | dict[str, float] | None]
    trace_sha256: str


class Summary(TypedDict, total=False):
    pooled: dict[str, dict[str, float | None]]


class Report(Summary):
    plan: Plan
    repeat: int
    runs: dict[str, Run]
    pairs: dict[str, Comparison]


Trace = tuple[list[list[int]], list[tuple[int, int]]]


def p95(values: list[float]) -> float | None:
    return sorted(values)[math.ceil(.95 * len(values)) - 1] if values else None


def worst_second(shown: list[tuple[int, int, int]]) -> dict[str, float] | None:
    """Slowest trailing second in one replay, including both endpoint updates."""
    first = 0
    worst = None
    for last, (time, tick, _) in enumerate(shown):
        if time - shown[0][0] < 1_000_000:
            continue
        # Include the interval crossing the left edge. Divide by its actual
        # duration so 16,667 us intervals report ~60 FPS, never a rounded 59.
        while time - shown[first + 1][0] >= 1_000_000:
            first += 1
        fps = (last - first) * 1_000_000 / (time - shown[first][0])
        if worst is None or fps < worst["fps"]:
            worst = dict(fps=fps, first=shown[first][1], last=tick)
    return worst


def presentation(log, case, pool):
    start, end = case["start"], case["end"]

    def rows(tag):
        return [r for r in eagl.counters(log, tag) if start <= r["update"] < end]

    frames = rows("eagl-compose")
    dispatch = rows("eagl-dispatch")
    for group in (frames, dispatch):
        if [r["update"] for r in group] != list(range(start, end)):
            raise ValueError("Missing, repeated or unordered composition or dispatch")
    if any(r["views"] > 3 for r in frames):
        raise ValueError("Invalid extra view count")

    expected = Counter()
    for r in frames:
        expected[r["update"], 0] = 1
        expected[r["update"], 1] = r["views"]
    # Callbacks may arrive out of order. Use the display timestamps and
    # require intermediate images to precede their own real frame.
    shown = sorted((r["us"], r["update"], -r["middle"]) for r in rows("shown") if r["us"])
    observed = Counter((n, -m) for _, n, m in shown)
    if observed - expected or any(a[1:] > b[1:] for a, b in pairwise(shown)):
        raise ValueError("Unexpected or out-of-order presentation")
    queued = {r["update"]: r["enqueue"] for r in dispatch}
    leads = [(t - queued[n]) / 1000 for t, n, m in shown if not m and 0 < queued[n] <= t]
    gaps = [(b[0] - a[0]) / 1000 for a, b in pairwise(shown)]
    timing = bench.presentation(log, case)
    complete = observed == expected and not timing["dropped"] and all(g > 0 for g in gaps)
    # A zero callback may mean the display was locked. Preserve the observed
    # rate for diagnosis, but never certify an incomplete run.
    worst = worst_second(shown)
    paired = {n for _, n, m in shown if m}
    stall = eagl.longest_gap(paired, start, end) if shown else None
    if worst:
        pool["seconds"].append(worst["fps"])
    if shown:
        pool["stalls"].append(stall["updates"] if stall else 0)
    pool["incomplete"] += not complete
    pool["leads"].extend(leads)
    pool["gaps"].extend(gaps)
    pool["paired"] += sum(bool(r["views"]) for r in frames)
    missing = sum((expected - observed).values())
    pool["missing"] += missing
    return dict(**eagl.view_coverage(frames, start, end),
                composed_middle=sum(r["views"] for r in frames),
                worst_second=worst, longest_without_shown_extra=stall,
                gaps_over_25ms=sum(g > 25 for g in gaps),
                lead_samples=len(leads), lead_p95_ms=p95(leads),
                lead_median_ms=statistics.median(leads) if leads else None,
                timestamps_complete=complete,
                real_without_timestamp=sum(not observed[n, 0] for n in range(start, end)),
                missing_timestamps=missing,
                **{k: timing[k] for k in ("presented", "middle", "dropped", "missing_real",
                                           "presented_fps", "gap_p95_ms", "gap_max_ms")})


def new_pool():
    return dict(cpu=[], leads=[], gaps=[], paired=0, missing=0, seconds=[], stalls=[], incomplete=0)


def pooled(pool):
    # Pool intervals within each replay. Never include time between processes.
    duration = sum(pool["gaps"])
    return dict(updates=len(pool["cpu"]), paired=pool["paired"], cpu_p95_ms=p95(pool["cpu"]),
                presented_fps=1000 * len(pool["gaps"]) / duration if duration else None,
                worst_second_fps=min(pool["seconds"], default=None),
                longest_without_shown_extra=max(pool["stalls"], default=None),
                incomplete_runs=pool["incomplete"], gap_max_ms=max(pool["gaps"], default=None),
                missing_timestamps=pool["missing"], gap_p95_ms=p95(pool["gaps"]),
                gaps_over_25ms=sum(g > 25 for g in pool["gaps"]),
                lead_samples=len(pool["leads"]), lead_p95_ms=p95(pool["leads"]))


def measure(log: str, case: perf.Checkpoint, pool) -> tuple[Run, Trace]:
    if "[test-audio] muted=1" not in log.splitlines():
        raise ValueError("Missing confirmation of test-only mute")
    eagl.play_sample(log, case)
    if any(r["packet_errors"] or r["errors"] for r in eagl.counters(log, "eagl-play")):
        raise ValueError("Renderer validation failed")
    motion = [r for r in eagl.counters(log, "eagl-motion") if case["start"] <= r["tick"] < case["end"]]
    renderer: dict[str, int | dict[str, int]] = {"samples": len(motion)}
    for key in ("actors", "rigid", "held", "paired"):
        renderer[key] = sum(r[key] for r in motion)
    raster = [r for r in eagl.counters(log, "eagl-raster") if case["start"] <= r["update"] < case["end"]]
    if raster:
        renderer["raster_widths"] = dict(Counter(str(r["width"]) for r in raster))
    raw = perf.measure(log, case)
    metrics: dict[str, float] = {}
    for key in METRICS:
        value = raw[key]
        if not isinstance(value, (int, float)):
            raise ValueError(f"Non-numeric performance metric {key}")
        metrics[key] = value
    timing = perf.records(log, "timing", case)
    pool["cpu"].extend(r["cpu"] / 1000 for r in timing)
    for ms in (50, 100):
        metrics[f"wall_gaps{ms}"] = sum(row["wall"] >= ms * 1000 for row in timing)
    trace = campaign.trace(log, case, 2, 0)
    controls = [(r["pad"], r["mountedShot"]) for r in perf.records(log, "scenario", case)]
    return Run(metrics=metrics, renderer=renderer, display=presentation(log, case, pool),
               trace_sha256=campaign.fingerprint([trace, controls])), (trace, controls)


def compare(before: Trace, after: Trace) -> str | None:
    trace, controls = before
    other, pads = after
    for i, (a, b) in enumerate(zip(controls, pads, strict=True)):
        if a != b:
            return f"update {trace[i][0]}, pad/mountedShot {a} -> {b}"
    return campaign.compare(trace, other)


def plan(args: argparse.Namespace, binaries: dict[str, Path]) -> Plan:
    names = (args.names or list(MISSIONS)) + args.stress
    if len(set(names)) != len(names):
        raise ValueError("Choose distinct checkpoints")
    library = {c["name"]: c for c in perf.library(perf.LIBRARY, names)}
    cases = [campaign.plan(library[n], 0, None) for n in names]
    for case in cases:
        case["settings"]["scale"] = args.scale
    if not args.names and any(c["mission"] != i or c["input"] != "action-v1"
                              for i, c in enumerate(cases[:len(MISSIONS)], 1)):
        raise ValueError("Expected one action-v1 checkpoint for each mission")
    switches = dict(RISING_SUN_TEST_MUTE="1", RISING_SUN_EAGL="direct", RISING_SUN_PRESENTATION="3",
                    RISING_SUN_CAMPAIGN_RATIO="2", RISING_SUN_CAMPAIGN_SEED="0", RISING_SUN_MOTION_REPORT="1")
    if args.offscreen:
        switches["RISING_SUN_OFFSCREEN"] = "1"
    hashes = {}
    for variant, binary in binaries.items():
        if not binary or b"[test-audio] muted=" not in binary.read_bytes():
            raise ValueError("Provide --before and --after executables with test mute support")
        hashes[variant] = perf.digest(binary)
    result = Plan(version=1, cases=cases, order=args.order, switches=switches, binary_sha256=hashes)
    if args.bodies:
        result["bodies"] = True
    if args.short_queue:
        if hashes["A"] != hashes["B"]:
            raise ValueError("Use the same executable for both sides of --short-queue")
        result["short_queue"] = True
    return result


def queue_observations(log, case, enabled):
    # A launch flag alone cannot confirm that Adaptive used a 60 Hz panel.
    start, end = case["start"], case["end"]
    rows = [r for r in eagl.counters(log, "eagl-raster") if r["update"] < end]
    window = [r for r in rows if r["update"] >= start]
    if ([r["update"] for r in window] != list(range(start, end)) or
            any(r.get("short_queue") != int(enabled) or r.get("early_trim") not in (0, 1)
                or (not enabled and r["early_trim"]) for r in window)):
        raise ValueError("Missing or unexpected Adaptive queue settings on a 60 Hz display")
    # A trim after restore can affect the entire measured window.
    return dict(enabled=enabled, warmup_trims=sum(r.get("early_trim", 0) for r in rows if r["update"] < start),
                trims=sum(r["early_trim"] for r in window))


def trial(root: Path, key: str, binary: Path, case: perf.Checkpoint, report: Report,
          read_only: bool, pool) -> tuple[Run, Trace]:
    path = root / (key + ".log")
    cached = report["runs"].get(key)
    switches = report["plan"]["switches"].copy()
    bodies = report["plan"].get("bodies") and key.endswith("-B")
    if bodies:
        switches["RISING_SUN_PERSISTENT_BODIES"] = "1"
    if report["plan"].get("short_queue") and key.endswith("-B"):
        switches["RISING_SUN_SHORT_QUEUE"] = "1"

    def read(log: str) -> tuple[Run, Trace]:
        data, trace = measure(log, case, pool)
        if report["plan"].get("short_queue"):
            data["queue"] = queue_observations(log, case, key.endswith("-B"))
        if report["plan"].get("bodies"):
            rows = eagl.counters(log, "bodies")
            if bool(rows) != bool(bodies):
                raise ValueError("Unexpected body tracker activity or missing observer")
            if rows:
                data["bodies"] = {k: max(row[k] for row in rows)
                                  for k in ("deaths", "captured", "unlinked", "frozen", "visible")}
        return data, trace

    digest = cached and cached.get("log_sha256")
    if digest and path.is_file() and digest == perf.digest(path):
        data, trace = read(path.read_text(errors="replace"))
        data["log_sha256"] = digest
        return data, trace
    if read_only:
        raise ValueError(f"No verified log for {key}")
    state = perf.LIBRARY / (case["sha256"] + ".sav")
    expected = report["plan"]["binary_sha256"][key[-1]]

    def verify():
        if perf.digest(binary) != expected or perf.digest(state) != case["sha256"]:
            raise ValueError("Binary or checkpoint changed during replay")

    verify()
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        folder = Path(tmp)
        log = perf.launch(case, folder, binary, state, extra_env=switches)
        perf.smoke.check(log, folder.rglob("enhanced-gameplay*.png"))
        data, trace = read(log)
        verify()
        (folder / "boot.log").replace(path)
        data["log_sha256"] = perf.digest(path)
        return data, trace


def print_run(key, data):
    m, d = data["metrics"], data["display"]

    def fmt(value):
        return "n/a" if value is None else f"{value:.2f}"

    stall = d["longest_without_extra"]
    worst = d["worst_second"]
    stamp = "complete" if d["timestamps_complete"] else f"incomplete (missing {d['missing_timestamps']})"
    widths = data["renderer"].get("raster_widths", {})
    detail = ", ".join(f"{width}px for {count} updates" for width, count in widths.items())
    raster = f"  raster {detail}" if detail else ""
    if "queue" in data:
        q = data["queue"]
        raster += f"  early trims {q['warmup_trims']} before + {q['trims']} during replay"
    print(f"{key}  game {m['fps']:.2f} FPS  speed {m['speed']:.2%}  CPU p95 {m['cpu_p95']:.2f} ms  "
          f"wall ≥50 ms {m['wall_gaps50']}  underruns {m['underruns']}  "
          f"paired {d['paired']}/{d['updates']}  extras {d['composed_middle']}  "
          f"longest without extras {stall['updates'] if stall else 0} updates  "
          f"display {fmt(d['presented_fps'])} FPS  worst second {fmt(worst and worst['fps'])} FPS  "
          f"gap p95/max {fmt(d['gap_p95_ms'])}/{fmt(d['gap_max_ms'])} ms  "
          f"gaps >25 ms {d['gaps_over_25ms']}  enqueue to display median/p95 "
          f"{fmt(d['lead_median_ms'])}/{fmt(d['lead_p95_ms'])} ms  timestamps {stamp}{raster}", flush=True)


def display_failures(display, args):
    longest = display["longest_without_extra"]
    if args.max_without_extra is not None and longest and longest["updates"] > args.max_without_extra:
        yield (f"B composed no extra views for {longest['updates']} updates "
               f"({longest['first']}–{longest['last']}, limit {args.max_without_extra})")
    if args.min_rolling_fps is not None:
        worst = display["worst_second"]
        if not display["timestamps_complete"] or not worst:
            yield "B needs complete display timestamps spanning at least one second"
        elif worst["fps"] < args.min_rolling_fps:
            yield (f"B fell to {worst['fps']:.2f} displayed FPS over updates "
                   f"{worst['first']}–{worst['last']} (minimum {args.min_rolling_fps})")


def run(args: argparse.Namespace) -> int:
    root = args.output.resolve()
    if perf.BUILD.resolve() not in root.parents:
        raise ValueError("Choose a private output directory under .build")
    target = root / "report.json"
    binaries = dict(A=args.before, B=args.after)
    report: Report
    if args.report_only or target.exists():
        report = json.loads(target.read_text())
        if args.short_queue and not report["plan"].get("short_queue"):
            raise ValueError("The saved run did not compare Adaptive queues")
        if not args.report_only and report["plan"] != plan(args, binaries):
            raise ValueError("Different binary or replay plan. Choose a new output directory")
    else:
        root.mkdir(parents=True, exist_ok=True)
        report = Report(plan=plan(args, binaries), repeat=0, runs={}, pairs={})

    def save():
        if not args.report_only:
            temp = target.with_suffix(".tmp")
            temp.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n")
            temp.replace(target)

    if not args.report_only:
        report["repeat"] = max(args.repeat, report["repeat"])
    report.pop("pooled", None)
    pools = defaultdict(new_pool)
    failed = False
    for rep in range(1, report["repeat"] + 1):
        order = report["plan"]["order"]
        if rep % 2 == 0:
            order = order[::-1]
        for case in report["plan"]["cases"]:
            perf.validate(case)
            name = f"{case['name']}-{rep}"
            pair = report["pairs"][name] = Comparison(order=order, complete=False, errors=[])
            traces: dict[str, Trace] = {}
            for variant in order:
                key = f"{name}-{variant}"
                pool = pools[case["input"] + "-" + variant]
                data, traces[variant] = trial(root, key, binaries[variant], case, report, args.report_only, pool)
                report["runs"][key] = data
                save()
                print_run(key, data)
                display = data["display"]
                if "queue" in data and (not display["timestamps_complete"] or
                                        display["lead_samples"] != display["updates"]):
                    error = (f"{variant} needs complete display and enqueue timestamps "
                             f"(missing {display['missing_timestamps']}, dropped {display['dropped']}, "
                             f"valid leads {display['lead_samples']}/{display['updates']})")
                    pair["errors"].append(error)
                    print(name, error, flush=True)
            pair["complete"] = True
            mismatch = compare(traces["A"], traces["B"])
            if mismatch:
                pair["errors"].append(mismatch)
            print(name, mismatch or "trace and controls match", flush=True)
            for error in display_failures(report["runs"][name + "-B"]["display"], args):
                pair["errors"].append(error)
                print(name, error, flush=True)
            failed |= bool(pair["errors"])
            save()
    if not failed:
        report["pooled"] = {key: pooled(pool) for key, pool in pools.items()}
        for key, summary in report["pooled"].items():
            print(key, json.dumps(summary))
        save()
    return int(failed)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="Defaults to the nine action-v1 campaign checkpoints")
    parser.add_argument("--stress", nargs="+", default=[], help="Append registered checkpoints")
    parser.add_argument("--scale", type=int, choices=(1, 2, 3, 4), default=perf.SETTINGS["scale"],
                        help="Compare both builds at this selected render scale (default 3)")
    parser.add_argument("--max-without-extra", type=int, metavar="UPDATES",
                        help="Fail if B exceeds this run of consecutive updates without an extra view")
    parser.add_argument("--min-rolling-fps", type=float, metavar="FPS",
                        help="Require this displayed rate in B's worst second and complete timestamps")
    parser.add_argument("--bodies", action="store_true", help="Enable frozen bodies on B only")
    parser.add_argument("--short-queue", action="store_true",
                        help="Test shorter Adaptive queue on B only with one build and a 60 Hz display")
    parser.add_argument("--before", type=Path, help="Baseline Enhanced executable (A)")
    parser.add_argument("--after", type=Path, help="Candidate Enhanced executable (B)")
    parser.add_argument("--order", choices=("AB", "BA"), default="AB")
    parser.add_argument("--repeat", type=int, default=1, help="Reverse the run order on even rounds")
    parser.add_argument("--offscreen", action="store_true", help="Allow hidden windows without display timestamps")
    parser.add_argument("--output", type=Path, required=True, help="Run or resume below .build")
    parser.add_argument("--report-only", action="store_true", help="Verify and measure saved logs without launching")
    args = parser.parse_args(argv)
    if args.short_queue and (args.offscreen or args.bodies):
        parser.error("--short-queue requires an on-screen comparison with no other trial switch")
    if args.max_without_extra is not None and args.max_without_extra < 0:
        parser.error("Use a nonnegative limit for updates without an extra view")
    if args.min_rolling_fps is not None and not 0 < args.min_rolling_fps < math.inf:
        parser.error("Use a positive finite minimum display rate")
    if args.repeat < 1:
        parser.error("Use a positive repeat count")
    try:
        return run(args)
    except subprocess.SubprocessError as exc:
        parser.error(type(exc).__name__)
    except (ValueError, KeyError, OSError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    raise SystemExit(main())
