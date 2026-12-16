#!/usr/bin/env python3
"""Functional checks for the Cephyr HIR tool.

The tests exercise the real executable: parsing, verification, rewrites,
scheduling, Archon MachineIR lowering, diagnostics, analysis output and the
content-addressed memo cache. They do not assert a particular rewrite count;
they assert observable structure and that the generated MachineIR passes the
same verifier the driver uses.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
CATALOG = HERE.parent
FIXTURES = HERE / "fixtures"


def tool() -> Path:
    explicit = os.environ.get("CEPHYR_HIR")
    candidates = [
        Path(explicit) if explicit else None,
        ROOT / "build/cephyr-profiles-make/cephyr-hir",
        ROOT / "build/cephyr-hir/cephyr-hir",
    ]
    for candidate in candidates:
        if candidate and candidate.is_file() and os.access(candidate, os.X_OK):
            return candidate
    raise SystemExit("cephyr-hir is not built; set CEPHYR_HIR or build the target")


def run(arguments: list[str], expect: int = 0) -> subprocess.CompletedProcess:
    completed = subprocess.run(
        [str(tool()), f"--catalog={CATALOG}", *arguments],
        text=True,
        capture_output=True,
    )
    if completed.returncode != expect:
        sys.stderr.write(completed.stdout)
        sys.stderr.write(completed.stderr)
        raise AssertionError(
            f"expected exit {expect}, got {completed.returncode}: {' '.join(arguments)}"
        )
    return completed


def test_fixtures() -> None:
    for fixture in sorted(FIXTURES.glob("*.hir")):
        completed = run(["--no-cache", str(fixture)])
        assert completed.stdout.startswith("archon-mir 1\n"), fixture
        assert "function" in completed.stdout, fixture
        assert completed.stdout.rstrip().endswith("end"), fixture


def test_algebra() -> None:
    completed = run(["--no-cache", str(FIXTURES / "algebra.hir")])
    assert "shl " in completed.stdout
    assert "const " in completed.stdout
    assert " 3\n" in completed.stdout


def test_narrow() -> None:
    completed = run(["--no-cache", str(FIXTURES / "narrow.hir")])
    assert "sext " in completed.stdout
    assert "trunc " in completed.stdout or "sext " in completed.stdout


def test_cfg() -> None:
    completed = run(["--no-cache", str(FIXTURES / "cfg.hir")])
    assert "cbr " in completed.stdout
    assert "br " in completed.stdout


def test_memory() -> None:
    completed = run(["--no-cache", str(FIXTURES / "memory.hir")])
    assert "load " in completed.stdout
    assert "store " in completed.stdout
    assert "call 4 touch" in completed.stdout
    assert "call - sink" in completed.stdout
    assert completed.stdout.index("function") < completed.stdout.index("import touch")


def test_cache() -> None:
    with tempfile.TemporaryDirectory() as directory:
        arguments = [
            f"--cache-dir={directory}",
            "--metrics",
            str(FIXTURES / "algebra.hir"),
        ]
        first = run(arguments)
        second = run(arguments)
        assert "cache_hit\",\"unit\":\"bool\",\"value\":0" in first.stderr
        assert "cache_hit\",\"unit\":\"bool\",\"value\":1" in second.stderr
        assert first.stdout == second.stdout


def test_round_trip() -> None:
    original = run(["--no-cache", str(FIXTURES / "memory.hir")])
    rewritten = run(["--no-cache", "--emit=hir", str(FIXTURES / "memory.hir")])
    with tempfile.NamedTemporaryFile("w", suffix=".hir", delete=False) as handle:
        handle.write(rewritten.stdout)
        path = handle.name
    try:
        again = run(["--no-cache", "--opt=0", path])
    finally:
        os.unlink(path)
    # The printed HIR is canonical; reparsing and lowering at -O0 must preserve
    # the same function/import structure and pass MachineIR verification.
    assert again.returncode == 0
    for token in ("function read_write", "import touch", "import sink"):
        assert token in again.stdout


def test_diagnostics_json() -> None:
    with tempfile.NamedTemporaryFile("w", suffix=".hir", delete=False) as handle:
        handle.write("hir 1\nmodule 1 0\nfunction @bad i64 (i64 %x) {\nentry:\n  ret %missing\n}\n")
        path = handle.name
    try:
        completed = run(["--no-cache", "--diagnostics=json", path], expect=1)
    finally:
        os.unlink(path)
    document = json.loads(completed.stderr.strip())
    codes = [entry["code"] for entry in document["diagnostics"]]
    assert any(code.startswith("hir.") for code in codes), codes


def test_analysis() -> None:
    completed = run(["--no-cache", "--emit=analysis", str(FIXTURES / "cfg.hir")])
    document = json.loads(completed.stdout)
    assert document["version"] == 1
    assert document["functions"][0]["name"] == "@sum_to"
    assert "instructions" in document["functions"][0]


def test_stats() -> None:
    completed = run(["--no-cache", "--emit=stats", str(FIXTURES / "algebra.hir")])
    document = json.loads(completed.stdout)
    assert document["functions"] == 1
    assert document["mir_bytes"] > 0
    assert document["rewrites"] > 0
    assert document["catalog"]


def main() -> int:
    tests = [
        test_fixtures,
        test_algebra,
        test_narrow,
        test_cfg,
        test_memory,
        test_round_trip,
        test_cache,
        test_diagnostics_json,
        test_analysis,
        test_stats,
    ]
    for test in tests:
        test()
        print(f"ok {test.__name__}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
