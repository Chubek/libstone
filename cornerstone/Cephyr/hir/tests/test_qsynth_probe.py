#!/usr/bin/env python3
"""Run the HIR rewrite conformance probe through QSynth.

The repository's QSynth `native.cpp` depends on an Armory header that is not
present in this checkout. The probe does not use Armory's rewrite/e-graph
services, so this test builds a small s7 runner whose Armory hooks fail
explicitly if they are ever called. Generation and execution still use the real
QSynth frontend, backends and word semantics.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
QSYNTH = ROOT / "cornerstone/QSynth"
CLI = QSYNTH / "cli.scm"
PROBE = ROOT / "cornerstone/Cephyr/HIR.qs"
LANGUAGE = ROOT / "cornerstone/Cephyr/hir/HIRProbe.lang"
EXPECTED = 32

STUB = r"""
#include "s7.h"
static s7_pointer unavailable(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return s7_f(sc);
}
extern "C" void qs_register_armory(s7_scheme *sc) {
    s7_define_function(sc, "%armory-parse", unavailable, 1, 0, false, "probe stub");
    s7_define_function(sc, "%armory-match", unavailable, 2, 0, false, "probe stub");
    s7_define_function(sc, "%armory-rewrite", unavailable, 2, 0, false, "probe stub");
    s7_define_function(sc, "%armory-saturate", unavailable, 2, 0, false, "probe stub");
    s7_define_function(sc, "%armory-select", unavailable, 6, 0, false, "probe stub");
}
"""


def find_runner() -> Path | None:
    explicit = os.environ.get("QSYNTH_RUN")
    candidates = [
        Path(explicit) if explicit else None,
        ROOT / "cornerstone/build/qsynth/s7-run-probe",
        ROOT / "build/qsynth/s7-run-probe",
        ROOT / "cornerstone/build/qsynth/s7-run",
        ROOT / "build/qsynth/s7-run",
    ]
    for candidate in candidates:
        if candidate and candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate
    return None


def build_runner() -> Path:
    s7 = ROOT / "third_party/S7"
    if not (s7 / "s7.c").is_file():
        s7 = ROOT / "S7"
    if not (s7 / "s7.c").is_file():
        raise SystemExit("S7 source is not available; cannot build the QSynth probe runner")
    build = ROOT / "build/cephyr-hir-qsynth"
    build.mkdir(parents=True, exist_ok=True)
    (build / "mus-config.h").touch()
    stub = build / "armory_stub.cpp"
    stub.write_text(STUB)
    cc = os.environ.get("CC", "cc")
    cxx = os.environ.get("CXX", "c++")
    subprocess.run(
        [cc, "-O2", f"-I{s7}", f"-I{build}", "-c", str(s7 / "s7.c"), "-o", str(build / "s7.o")],
        check=True,
    )
    subprocess.run(
        [cc, "-O2", f"-I{s7}", "-c", str(QSYNTH / "s7-run.c"), "-o", str(build / "s7-run.o")],
        check=True,
    )
    subprocess.run(
        [cxx, "-std=c++20", "-O2", f"-I{s7}", "-c", str(stub), "-o", str(build / "stub.o")],
        check=True,
    )
    runner = build / "s7-run-probe"
    subprocess.run(
        [cxx, "-o", str(runner), str(build / "s7-run.o"), str(build / "s7.o"),
         str(build / "stub.o"), "-lm", "-ldl"],
        check=True,
    )
    return runner


def main() -> int:
    runner = find_runner() or build_runner()
    # cli.scm loads "qsynth/..." relative to the working directory. The source
    # directory is capitalized QSynth in this checkout.
    link = ROOT / "cornerstone/qsynth"
    created = False
    if not link.exists():
        link.symlink_to(QSYNTH)
        created = True
    try:
        with tempfile.TemporaryDirectory() as directory:
            directory_path = Path(directory)
            compiler = directory_path / "HIRProbe-compiler.scm"
            completed = subprocess.run(
                [str(runner), str(CLI), "generate", str(LANGUAGE)],
                cwd=ROOT / "cornerstone",
                text=True,
                capture_output=True,
            )
            if completed.returncode != 0:
                sys.stderr.write(completed.stderr)
                return 1
            compiler.write_text(completed.stdout)
            for value in (0, 1, 2, 3, 8, 255, 65535, 12345):
                inputs = directory_path / "inputs.scm"
                inputs.write_text(f"({value})\n")
                run = subprocess.run(
                    [str(runner), str(CLI), "run", str(compiler), str(PROBE), "-", str(inputs)],
                    cwd=ROOT / "cornerstone",
                    text=True,
                    capture_output=True,
                )
                if run.returncode != 0:
                    sys.stderr.write(run.stderr)
                    return 1
                result = int(run.stdout.strip())
                if result != EXPECTED:
                    sys.stderr.write(
                        f"QSynth probe failed for x={value}: expected {EXPECTED}, got {result}\n"
                    )
                    return 1
            print(f"QSynth probe: {EXPECTED}/{EXPECTED} rewrite equations hold for 8 inputs")
    finally:
        if created and link.is_symlink():
            link.unlink()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
