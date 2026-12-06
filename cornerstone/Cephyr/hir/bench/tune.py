#!/usr/bin/env python3
"""Tune the Cephyr HIR optimiser with Moonstone Mahak.

The harness treats cephyr-hir as a custom-command target.  Mahak measures the
process wall clock and parses the MAHAK-METRIC records that cephyr-hir writes on
stderr, so speed (wall) and storage (emitted MachineIR bytes) are measured by
the same engine and stored in the same session document.

The search is a small coordinate refinement rather than an unbounded sweep:
round 1 covers the whole grid, rounds 2 and 3 narrow the window around the
current best.  The selected configuration is written to
`hir/bench/tuned.json`; the raw measurements and Pareto front are retained.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
FIXTURES = HERE / "fixtures"
RESULTS = HERE / "results"

BENCHMARKS = ["algebra", "dense", "loop", "cfg", "narrow", "memory", "parallel", "mixed"]


def find_tool(env: str, candidates: list[Path], name: str) -> Path:
    explicit = os.environ.get(env)
    if explicit:
        path = Path(explicit)
        if path.is_file():
            return path
        raise SystemExit(f"{env}={explicit} is not a file")
    for candidate in candidates:
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate
    from_path = shutil.which(name)
    if from_path:
        return Path(from_path)
    raise SystemExit(f"cannot find {name}; set {env} or build it first")


def locate() -> tuple[Path, Path]:
    hir = find_tool(
        "CEPHYR_HIR",
        [
            REPO / "build/cephyr-profiles-make/cephyr-hir",
            REPO / "build/cephyr-hir/cephyr-hir",
            REPO / "build/cephyr-hir",
        ],
        "cephyr-hir",
    )
    mahak = find_tool(
        "MAHAK",
        [
            REPO / "build/libstone-root/moonstone/mahak/mahak",
            REPO / "build/presets/default/moonstone/mahak/mahak",
        ],
        "mahak",
    )
    return hir, mahak


def parameter_grid(round_index: int, best: dict | None, windows: list[int]) -> list[dict]:
    if round_index == 0 or best is None:
        opts = [0, 1, 2, 3]
    else:
        opts = sorted({max(0, best["opt"] - 1), best["opt"], min(3, best["opt"] + 1)})
    # Scheduling stays enabled: the tuning question is which optimisation level
    # and lookahead window give the best speed/storage trade-off, not whether to
    # skip the scheduling stage the pipeline is required to run.
    schedules = [True]
    combos = []
    for opt in opts:
        for window in windows:
            for schedule in schedules:
                combos.append({"opt": opt, "window": window, "schedule": schedule})
    # Stable de-duplication.
    seen = set()
    out = []
    for combo in combos:
        key = (combo["opt"], combo["window"], combo["schedule"])
        if key not in seen:
            seen.add(key)
            out.append(combo)
    return out


def manifest(hir: Path, combos: list[dict], repetitions: int) -> dict:
    values = {
        "opt": sorted({str(c["opt"]) for c in combos}),
        "window": sorted({str(c["window"]) for c in combos}),
        "schedule": ["--schedule"],
    }
    # Mahak expands the full Cartesian product. Unused combinations are
    # harmless and make the grid independent of Mahak's ordering.
    benchmarks = []
    for name in BENCHMARKS:
        benchmarks.append(
            {
                "id": name,
                "group": "hir",
                "tags": ["hir", "optimizer"],
                "modes": ["execute-only"],
                "fixtures": [{"name": "source", "path": str(FIXTURES / f"{name}.hir")}],
                "oracle": {"kind": "exit-code", "expected_exit": 0},
                "metrics": [
                    {"name": "wall", "unit": "ns", "direction": "lower", "primary": True},
                    {"name": "mir_bytes", "unit": "bytes", "direction": "lower"},
                    {"name": "hir_bytes", "unit": "bytes", "direction": "lower"},
                    {"name": "rewrites", "unit": "count", "direction": "lower"},
                    {"name": "peak_live", "unit": "values", "direction": "lower"},
                    {"name": "scheduled_cycles", "unit": "cycles", "direction": "lower"},
                ],
                "sampling": {"repetitions": repetitions, "warmup": 1},
            }
        )
    return {
        "schema": 1,
        "id": "cephyr-hir-tuning",
        "version": "1.0.0",
        "description": "Cephyr HIR speed and MachineIR storage tuning with Mahak.",
        "seed": 20260101,
        "defaults": {
            "warmup": 1,
            "repetitions": repetitions,
            "timeout_ms": 60000,
            "measurement": "warm-process",
        },
        "targets": [
            {
                "id": "cephyr-hir",
                "kind": "custom-command",
                "description": "Cephyr HIR analyser, rewriter and Archon MachineIR lowerer",
                "parameters": [
                    {"name": "opt", "values": values["opt"]},
                    {"name": "window", "values": values["window"]},
                    {"name": "schedule", "values": values["schedule"]},
                ],
                "execute": {
                    "argv": [
                        str(hir),
                        f"--catalog={REPO / 'cornerstone/Cephyr/hir'}",
                        "--opt={param:opt}",
                        "--window={param:window}",
                        "{param:schedule}",
                        "--no-cache",
                        "--metrics",
                        "-o",
                        "{work}/out.mir",
                        "{fixture:source}",
                    ]
                },
            }
        ],
        "benchmarks": benchmarks,
    }


def run_round(hir: Path, mahak: Path, combos: list[dict], repetitions: int, label: str) -> dict:
    RESULTS.mkdir(parents=True, exist_ok=True)
    store = RESULTS / f"store-{label}"
    work = RESULTS / f"work-{label}"
    for path in (store, work):
        if path.exists():
            shutil.rmtree(path)
    manifest_path = RESULTS / f"manifest-{label}.json"
    out_path = RESULTS / f"session-{label}.json"
    manifest_path.write_text(json.dumps(manifest(hir, combos, repetitions), indent=2) + "\n")
    command = [
        str(mahak),
        "run",
        str(manifest_path),
        "--store",
        str(store),
        "--work-root",
        str(work),
        "--format",
        "json",
        "--out",
        str(out_path),
    ]
    print("+", " ".join(command), flush=True)
    completed = subprocess.run(command, text=True, capture_output=True)
    if completed.returncode != 0:
        sys.stderr.write(completed.stdout)
        sys.stderr.write(completed.stderr)
        raise SystemExit(f"mahak run failed with {completed.returncode}")
    return json.loads(out_path.read_text())


def parameter_values(run: dict) -> dict:
    values = {}
    for parameter in run.get("parameters", []):
        values[parameter["name"]] = parameter.get("value")
    return values


def aggregate(session: dict) -> list[dict]:
    by_case: dict[tuple, dict] = {}
    for run in session.get("runs", []):
        if run.get("status") != "completed":
            continue
        values = parameter_values(run)
        try:
            key = (int(values["opt"]), int(values["window"]), values["schedule"] == "--schedule")
        except (KeyError, TypeError, ValueError):
            continue
        entry = by_case.setdefault(
            key,
            {
                "opt": key[0],
                "window": key[1],
                "schedule": key[2],
                "wall": {},
                "mir_bytes": {},
                "hir_bytes": {},
                "rewrites": {},
                "peak_live": {},
                "scheduled_cycles": {},
            },
        )
        for sample in run.get("samples", []):
            observation = sample.get("observation", {})
            metric = observation.get("metric")
            if metric not in entry or not observation.get("valid", False):
                continue
            entry[metric].setdefault(run["benchmark_id"], []).append(float(observation["value"]))
    aggregated = []
    for entry in by_case.values():
        result = {
            "opt": entry["opt"],
            "window": entry["window"],
            "schedule": entry["schedule"],
            "wall": sum(statistics.median(v) for v in entry["wall"].values()),
            "mir_bytes": sum(statistics.median(v) for v in entry["mir_bytes"].values()),
            "hir_bytes": sum(statistics.median(v) for v in entry["hir_bytes"].values()),
            "rewrites": sum(statistics.median(v) for v in entry["rewrites"].values()),
            "peak_live": max((statistics.median(v) for v in entry["peak_live"].values()), default=0),
            "scheduled_cycles": sum(
                statistics.median(v) for v in entry["scheduled_cycles"].values()
            ),
            "benchmarks": len(entry["wall"]),
        }
        if result["benchmarks"] == len(BENCHMARKS):
            aggregated.append(result)
    return aggregated


def score(rows: list[dict]) -> None:
    min_wall = min(row["wall"] for row in rows) or 1.0
    min_mir = min(row["mir_bytes"] for row in rows) or 1.0
    min_cycles = min(row["scheduled_cycles"] for row in rows) or 1.0
    for row in rows:
        row["score"] = (
            0.35 * (row["wall"] / min_wall)
            + 0.35 * (row["scheduled_cycles"] / min_cycles)
            + 0.30 * (row["mir_bytes"] / min_mir)
        )


def pareto(rows: list[dict]) -> list[dict]:
    front = []
    for row in rows:
        dominated = any(
            other["wall"] <= row["wall"]
            and other["mir_bytes"] <= row["mir_bytes"]
            and (other["wall"] < row["wall"] or other["mir_bytes"] < row["mir_bytes"])
            for other in rows
        )
        if not dominated:
            front.append(row)
    front.sort(key=lambda row: (row["wall"], row["mir_bytes"]))
    return front


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--rounds", type=int, default=3)
    arguments = parser.parse_args()

    hir, mahak = locate()
    print(f"cephyr-hir: {hir}\nmahak:      {mahak}")
    RESULTS.mkdir(parents=True, exist_ok=True)

    best = None
    history = []
    all_rows: dict[tuple, list[dict]] = {}
    for round_index in range(arguments.rounds):
        if round_index == 0:
            windows = [4, 8, 16, 32]
        elif round_index == 1:
            windows = sorted({max(2, best["window"] // 2), best["window"], best["window"] * 2})
        else:
            windows = sorted(
                {
                    max(2, best["window"] - 2),
                    best["window"],
                    best["window"] + 2,
                }
            )
        combos = parameter_grid(round_index, best, windows)
        label = f"round{round_index + 1}"
        session = run_round(hir, mahak, combos, arguments.repetitions, label)
        rows = aggregate(session)
        if not rows:
            raise SystemExit("mahak produced no complete measurement rows")
        score(rows)
        for row in rows:
            all_rows.setdefault((row["opt"], row["window"], row["schedule"]), []).append(row)
        best = min(rows, key=lambda row: (row["score"], row["wall"], row["mir_bytes"]))
        history.append(
            {
                "round": round_index + 1,
                "combos": len(rows),
                "best": best,
            }
        )
        print(
            f"round {round_index + 1}: best opt={best['opt']} window={best['window']} "
            f"schedule={best['schedule']} score={best['score']:.4f} "
            f"wall={best['wall']:.0f}ns mir={best['mir_bytes']:.0f}B"
        )

    # Rounds may measure the same configuration more than once. Keep the
    # per-field median across rounds so the final selection is not decided by a
    # single noisy wall-time sample.
    rows = []
    for group in all_rows.values():
        rows.append(
            {
                "opt": group[0]["opt"],
                "window": group[0]["window"],
                "schedule": group[0]["schedule"],
                "wall": statistics.median(row["wall"] for row in group),
                "mir_bytes": statistics.median(row["mir_bytes"] for row in group),
                "hir_bytes": statistics.median(row["hir_bytes"] for row in group),
                "rewrites": statistics.median(row["rewrites"] for row in group),
                "peak_live": statistics.median(row["peak_live"] for row in group),
                "scheduled_cycles": statistics.median(
                    row["scheduled_cycles"] for row in group
                ),
                "benchmarks": group[0]["benchmarks"],
                "rounds": len(group),
            }
        )
    score(rows)
    front = pareto(rows)
    selected = min(rows, key=lambda row: (row["score"], row["wall"], row["mir_bytes"]))
    document = {
        "schema": 1,
        "tool": "cephyr-hir",
        "benchmark": "hir-speed-storage",
        "selected": selected,
        "pareto": front,
        "rounds": history,
        "measurements": sorted(
            rows, key=lambda row: (row["opt"], row["window"], row["schedule"])
        ),
        "notes": [
            "wall is the sum of the per-benchmark median process wall times",
            "mir_bytes is the sum of the per-benchmark median emitted MachineIR byte counts",
            "score weights compile wall 0.35, estimated cycles 0.35 and storage 0.30",
            "cache is disabled so the measurement includes analysis, rewriting and lowering",
        ],
    }
    (HERE / "tuned.json").write_text(json.dumps(document, indent=2) + "\n")

    lines = [
        "# HIR tuning result",
        "",
        "Generated by `hir/bench/tune.py` using Moonstone Mahak.",
        "",
        f"Selected: `--opt={selected['opt']} --window={selected['window']} "
        f"{'--schedule' if selected['schedule'] else '--no-schedule'}`",
        "",
        f"- speed (sum of medians): {selected['wall']:.0f} ns",
        f"- storage (sum of medians): {selected['mir_bytes']:.0f} bytes",
        f"- estimated scheduled cycles: {selected['scheduled_cycles']:.0f}",
        f"- rewrites: {selected['rewrites']:.0f}",
        f"- peak live values: {selected['peak_live']:.0f}",
        f"- score: {selected['score']:.4f}",
        "",
        "## Pareto front",
        "",
        "| opt | window | schedule | wall ns | MachineIR bytes | score |",
        "| --- | --- | --- | --- | --- | --- |",
    ]
    for row in front:
        lines.append(
            f"| {row['opt']} | {row['window']} | "
            f"{'on' if row['schedule'] else 'off'} | {row['wall']:.0f} | "
            f"{row['mir_bytes']:.0f} | {row['score']:.4f} |"
        )
    lines += [
        "",
        "## Notes",
        "",
        "The wall metric covers analysis, rewriting, scheduling and MachineIR",
        "lowering with the memo cache disabled. Storage is the actual emitted",
        "`archon-mir 1` byte count, not a model estimate. Measurements are",
        "repeated in fresh processes; only observations Mahak marked valid are",
        "aggregated.",
    ]
    (HERE / "TUNED.md").write_text("\n".join(lines) + "\n")
    print(f"wrote {HERE / 'tuned.json'} and {HERE / 'TUNED.md'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
