#!/usr/bin/env python3
"""Measure end-to-end CLI subprocess latency; output machine-readable JSON."""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import statistics
import subprocess
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("source", type=Path)
    parser.add_argument("--format", default="html",
                        choices=("html", "xhtml", "pdf", "ps", "epub", "md", "text", "docir", "mathml"))
    parser.add_argument("--runs", type=int, default=10)
    parser.add_argument("--warmup", type=int, default=1)
    args = parser.parse_args()
    if args.runs < 1 or args.warmup < 0:
        parser.error("runs must be positive and warmup nonnegative")
    exe, source = args.executable.resolve(), args.source.resolve()
    source_bytes = source.read_bytes()
    command = [str(exe), "-f", args.format, "-o", "-", str(source)]
    samples, digests, sizes = [], set(), set()
    for i in range(args.warmup + args.runs):
        start = time.perf_counter_ns()
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        elapsed = (time.perf_counter_ns() - start) / 1e6
        if result.returncode:
            raise SystemExit(f"command failed ({result.returncode}): {result.stderr.decode(errors='replace')}")
        if not result.stdout:
            raise SystemExit("command produced empty output")
        if i >= args.warmup:
            samples.append(elapsed)
            digests.add(hashlib.sha256(result.stdout).hexdigest())
            sizes.add(len(result.stdout))
    print(json.dumps({
        "command": command, "platform": platform.platform(), "python": platform.python_version(),
        "source_bytes": len(source_bytes), "source_sha256": hashlib.sha256(source_bytes).hexdigest(),
        "warmup": args.warmup, "runs": args.runs, "elapsed_ms": samples,
        "median_ms": statistics.median(samples), "min_ms": min(samples), "max_ms": max(samples),
        "output_bytes": sorted(sizes), "output_sha256": sorted(digests),
        "deterministic_across_measured_runs": len(digests) == 1,
        "measurement": "wall-clock CLI process including startup, file read and stdout capture"
    }, indent=2))


if __name__ == "__main__":
    main()
