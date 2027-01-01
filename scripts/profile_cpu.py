#!/usr/bin/env python3
"""Rank self samples on the combined game and graphics thread of Enhanced."""

import argparse
from collections import Counter
import json
from pathlib import Path
import re
import subprocess
import tempfile
import time

if __package__:
    from . import performance as perf
else:
    import performance as perf


def self_samples(report: str) -> Counter[str]:
    """Subtract immediate children only. Don't count idle helper threads or ancestors."""
    counts: Counter[str] = Counter()
    stack: list[tuple[str, int]] = []
    total = 0
    for line in report.splitlines():
        if not total:
            thread = re.fullmatch(r"    (\d+) Thread_\d+: CPU-GPU thread", line)
            if thread:
                total = int(thread[1])
            continue
        if not line.startswith("    +"):
            break
        row = re.fullmatch(r"(    [ +!:|]+)(\d+) (.+)", line)
        if not row:
            raise ValueError("Unrecognized sample call graph row")
        depth, odd = divmod(len(row[1]) - 4, 2)
        hits = int(row[2])
        symbol = row[3].split("  (in ", 1)[0]
        if odd or not 1 <= depth <= len(stack) + 1:
            raise ValueError("Missing parent in sample call graph")
        while len(stack) >= depth:
            parent, remaining = stack.pop()
            counts[parent] += remaining
        if stack:
            parent, remaining = stack[-1]
            if remaining < hits:
                raise ValueError("Child counts exceed parent in sample call graph")
            stack[-1] = parent, remaining - hits
        stack.append((symbol, hits))
    for symbol, remaining in stack:
        counts[symbol] += remaining
    if not total or sum(counts.values()) != total:
        raise ValueError("Missing or incomplete CPU-GPU thread samples")
    return +counts


def capture(process: subprocess.Popen, directory: Path, case: perf.Window) -> None:
    """Wait for warm-up to end, then sample the replay PID, never an interactive game."""
    marker = f"[timing] update={case['start']} "
    deadline = time.monotonic() + 60
    while process.poll() is None and time.monotonic() < deadline:
        if marker in (directory / "boot.log").read_text(errors="replace"):
            # Leave room for sampling startup and the final screenshot outside the window.
            seconds = min(6, (case["end"] - case["start"]) // 30 - 1)
            subprocess.run(["/usr/bin/sample", str(process.pid), str(seconds), "1",
                            "-file", directory / "sample.txt"], check=True, timeout=seconds + 30)
            return
        time.sleep(0.075)
    raise ValueError(f"Replay did not reach update {case['start']}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="Default to every registered checkpoint")
    parser.add_argument("--binary", type=Path, default=perf.BINARY)
    parser.add_argument("--all-missions", action="store_true", help="Require all nine missions")
    args = parser.parse_args()
    cases = perf.library(perf.LIBRARY, args.names)
    if args.all_missions and len({c["mission"] for c in cases}) != len(perf.MISSIONS):
        parser.error("Register a checkpoint in each of the nine missions first")
    root = Path(tempfile.mkdtemp(prefix="cpu-", dir=perf.BUILD))
    binary_sha256 = perf.digest(args.binary)
    scenes = {}
    totals = Counter()
    print("Profile", root, flush=True)
    for case in cases:
        name = case["name"]
        directory = root / name
        directory.mkdir()
        log = perf.launch(case, directory, args.binary, perf.LIBRARY / (case["sha256"] + ".sav"),
                          on_start=capture)
        perf.smoke.check(log, directory.rglob("enhanced-gameplay*.png"))
        perf.measure(log, case)  # Require continuous in-mission evidence, discard sampled timings.
        counts = self_samples((directory / "sample.txt").read_text(errors="replace"))
        scenes[name] = dict(case=case, samples=dict(counts.most_common()))
        totals.update(counts)
        report = dict(binary_sha256=binary_sha256, scenes=scenes, total=dict(totals.most_common()))
        (root / "profile.json").write_text(json.dumps(report, indent=2) + "\n")
        print(name, sum(counts.values()), "samples", flush=True)
    for symbol, hits in totals.most_common(25):
        print(f"{hits:7d}  {symbol}")


if __name__ == "__main__":
    main()
