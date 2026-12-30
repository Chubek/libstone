#!/usr/bin/env python3
"""Measure fresh-process frontend/verification latency; not a throughput claim."""
import argparse
import os
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


def measure(command, repeats):
    samples = []
    for _ in range(repeats):
        start = time.perf_counter()
        subprocess.run([str(x) for x in command], check=True,
                       stdout=subprocess.DEVNULL)
        samples.append(time.perf_counter() - start)
    return samples


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--kerncc", type=Path, required=True)
    p.add_argument("--kernir", type=Path, required=True)
    p.add_argument("--repeats", type=int, default=5)
    args = p.parse_args()
    if args.repeats < 1:
        p.error("--repeats must be positive")
    kcc, kir = args.kerncc.resolve(strict=True), args.kernir.resolve(strict=True)
    sample = Path(__file__).resolve().parents[2] / "examples/arithmetic.h"
    with tempfile.TemporaryDirectory(prefix="kerncc-benchmark-", dir=os.environ.get("TMPDIR")) as tmp:
        out = Path(tmp) / "a.krnir"
        for preset in ("One-and-Done", "Ever-Lasting"):
            cmd = [kcc, "--preset", preset, sample, "-o", out]
            subprocess.run([str(x) for x in cmd], check=True)  # warmup
            times = measure(cmd, args.repeats)
            print(f"{preset}: n={len(times)} median={statistics.median(times):.6f}s "
                  f"min={min(times):.6f}s max={max(times):.6f}s bytes={out.stat().st_size}")
        cmd = [kir, "verify", out]
        subprocess.run([str(x) for x in cmd], check=True, stdout=subprocess.DEVNULL)
        times = measure(cmd, args.repeats)
        print(f"verify Ever-Lasting: n={len(times)} median={statistics.median(times):.6f}s "
              f"min={min(times):.6f}s max={max(times):.6f}s")


if __name__ == "__main__":
    main()
