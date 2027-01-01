#!/usr/bin/env python3
"""Muted, offscreen campaign checks. Use trusted private checkpoints only."""

import argparse
from collections.abc import Sequence
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path

if __package__:
    from . import performance as perf
else:
    import performance as perf

RATIOS = {"4:3": 0, "16:10": 1, "16:9": 2, "21:9": 3}
FIELDS = ("update", "timer", "shots", "ammo", "buttons", "sticks", "pressure",
          "x", "y", "z", "yaw", "pitch", "actors", "living", "friendly",
          "moving", "cover", "decisions", "positions")


def trace(log: str, case: perf.Checkpoint, ratio: int, seed: int) -> list[list[int]]:
    game = perf.records(log, "scenario", case)
    actors = perf.records(log, "campaign", case)
    rows = []
    for player, scene in zip(game, actors, strict=True):
        n = player["update"]
        if (scene["valid"] != 1 or scene["seed"] != seed or scene["ratio"] != ratio
                or player["map"] != 1 or player["level"] != perf.LEVELS[case["mission"] - 1]
                or player["fov"] != case["settings"]["fov"]):
            raise ValueError(f"Invalid player, actor list or replay settings at {n}")
        state = player | scene
        rows.append([state[k] for k in FIELDS])
    if seed:
        if not any(s["pressure"] & 255 for s in actors):
            raise ValueError("Randomized fire pulse missing from port 1")
    elif case["input"] == "action-v1" and game[-1]["pad"] != 7:
        raise ValueError("Missing replay controls")
    elif case["input"] == "sustained-v1":
        perf.check_fire(game, actors)
    return rows


Trace = Sequence[Sequence[int]]


def fingerprint(rows: Trace | Sequence[Trace]) -> str:
    return hashlib.sha256(json.dumps(rows, separators=(",", ":")).encode()).hexdigest()


def compare(expected: list[list[int]], actual: list[list[int]]) -> str | None:
    if len(expected) != len(actual):
        raise ValueError("Different replay lengths")
    for a, b in zip(expected, actual, strict=True):
        if a != b:
            if len(a) != len(FIELDS) or len(b) != len(FIELDS):
                raise ValueError("Bad trace schema")
            changed = [f"{k} {old} -> {new}" for k, old, new in zip(FIELDS, a, b, strict=True) if old != new]
            return f"update {b[0]}, " + ", ".join(changed)
    return None


def replay(case, ratio, seed, binary, directory, direct=False):
    env = dict(RISING_SUN_CAMPAIGN_RATIO=str(ratio), RISING_SUN_CAMPAIGN_SEED=str(seed),
               RISING_SUN_OFFSCREEN="1")
    if direct:
        env.update(RISING_SUN_EAGL="direct", RISING_SUN_PRESENTATION="3")
    log = perf.launch(case, directory, binary, perf.LIBRARY / (case["sha256"] + ".sav"),
                      extra_env=env)
    return trace(log, case, ratio, seed)


def plan(case: perf.Checkpoint, seed: int, updates: int | None) -> perf.Checkpoint:
    if updates and case["start"] + updates - 1 > case["end"]:
        raise ValueError("Requested window exceeds checkpoint")
    return {**case, "settings": {**case["settings"], "budget": perf.smoke.PERFORMANCE_CPU},
            "end": case["start"] + updates - 1 if updates else case["end"],
            "input": "action-v1" if seed else case["input"]}


def run(args: argparse.Namespace) -> int:
    cases = perf.library(perf.LIBRARY, args.names)
    if args.all_missions and {c["mission"] for c in cases} != set(range(1, len(perf.MISSIONS) + 1)):
        raise ValueError("Provide one or more checkpoints for each mission")
    baseline = json.loads(args.compare.read_text()) if args.compare else None
    out = Path(tempfile.mkdtemp(dir=perf.BUILD, prefix="campaign-"))
    print(out, flush=True)
    runs = {}
    report = dict(version=1, fields=list(FIELDS), seed=args.seed, direct=args.direct, runs=runs)
    failed = False
    for original in cases:
        case = plan(original, args.seed, args.updates)
        reference = None
        for aspect in args.aspects:
            ratio = RATIOS[aspect]
            key = f"{case['name']}-{ratio}"
            directory = out / key
            directory.mkdir()
            errors: list[str] = []
            result = dict(case=case, aspect=aspect, errors=errors)
            runs[key] = result
            try:
                rows = replay(case, ratio, args.seed, args.binary, directory, args.direct)
                runs[key] = dict(result, rows=rows, digest=fingerprint(rows))
                if reference is None:
                    reference = rows
                mismatch = compare(reference, rows)
                if mismatch:
                    errors.append(f"versus {args.aspects[0]} at {mismatch}")
                if baseline is not None:
                    expected = baseline["runs"][key]
                    if (baseline["version"] != 1 or baseline["fields"] != list(FIELDS)
                            or baseline["seed"] != args.seed or expected["case"] != case
                            or expected["aspect"] != aspect or expected["errors"]
                            or fingerprint(expected["rows"]) != expected["digest"]):
                        raise ValueError("Unusable baseline or different replay plan")
                    mismatch = compare(expected["rows"], rows)
                    if mismatch:
                        errors.append(f"versus baseline at {mismatch}")
            except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
                errors.append(str(exc))
            failed |= bool(errors)
            print(key, " | ".join(errors) or "match", flush=True)
            (out / "report.json").write_text(json.dumps(report) + "\n")
    return int(failed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="Defaults to all registered checkpoints")
    parser.add_argument("--seed", type=int, default=0, help="Nonzero replaces the registered input with random bursts")
    parser.add_argument("--aspects", nargs="+", choices=RATIOS, default=["4:3", "16:9", "21:9"])
    parser.add_argument("--updates", type=int, help="Use the first N updates of each window (minimum 151)")
    parser.add_argument("--binary", type=Path, default=perf.BINARY)
    parser.add_argument("--direct", action="store_true", help="Request Direct and Adaptive for comparison")
    parser.add_argument("--all-missions", action="store_true")
    parser.add_argument("--compare", type=Path, help="Previous local report.json")
    args = parser.parse_args()
    if (not 0 <= args.seed < 2**32 or len(set(args.aspects)) != len(args.aspects)
            or args.updates is not None and args.updates < 151):
        parser.error("Use a 32-bit unsigned seed, distinct aspects and at least 151 updates")
    try:
        return run(args)
    except (OSError, ValueError, KeyError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    raise SystemExit(main())
