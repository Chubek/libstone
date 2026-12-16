#!/usr/bin/env python3
"""Clause-indexed ISO C11 conformance runner for the Cephyr frontend.

Each case under ``tests/c11_conformance/`` is listed in ``cases.json`` with the
C11 clause it exercises. Positive cases must be accepted by
``cephyr -std=c11 -fsyntax-only`` (and may carry ``--emit-ast=json`` checks).
Negative cases must be rejected with a specific, stable diagnostic code and
message fragment. Cases marked ``unsupported`` document an explicit
implementation limit and must still be rejected with the cited diagnostic.

The runner exits nonzero on any failure, so it can be registered with CTest.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


HERE = Path(__file__).resolve().parent
SUITE = HERE / "c11_conformance"
MANIFEST = SUITE / "cases.json"
REPO_ROOT = HERE.parents[2]
DEFAULT_CEPHYR = REPO_ROOT / "build" / "cephyr-profiles-make" / "cephyr"


class CaseFailure(Exception):
    pass


def resolve_cephyr(explicit: str | None) -> Path:
    if explicit:
        return Path(explicit).expanduser().resolve()
    env = os.environ.get("CEPHYR")
    if env:
        return Path(env).expanduser().resolve()
    return DEFAULT_CEPHYR.resolve()


def clean_environment(work: Path) -> dict[str, str]:
    env = os.environ.copy()
    env.pop("CEPHYR_CONFIG", None)
    env["LC_ALL"] = "C"
    env["XDG_CACHE_HOME"] = str(work / "cache")
    env["TMPDIR"] = str(work / "tmp")
    (work / "tmp").mkdir(parents=True, exist_ok=True)
    return env


def run_driver(cephyr: Path, args: list[str], cwd: Path, env: dict[str, str],
               timeout: float) -> subprocess.CompletedProcess[str]:
    try:
        return subprocess.run(
            [str(cephyr), *args],
            cwd=cwd, env=env, capture_output=True, text=True, timeout=timeout,
        )
    except subprocess.TimeoutExpired as exc:
        raise CaseFailure(f"driver timed out after {timeout}s: {exc}") from exc


def walk_json(document: object, path: list[object]) -> object:
    node = document
    for step in path:
        if isinstance(step, int):
            if not isinstance(node, list) or not -len(node) <= step < len(node):
                raise CaseFailure(f"AST path step {step!r} is not a valid list index")
            node = node[step]
        else:
            if not isinstance(node, dict) or step not in node:
                raise CaseFailure(f"AST path step {step!r} is missing")
            node = node[step]
    return node


def check_positive(case: dict, cephyr: Path, work: Path, env: dict[str, str],
                   timeout: float) -> None:
    source = SUITE / case["file"]
    result = run_driver(cephyr, ["-std=c11", "-fsyntax-only", str(source)],
                        work, env, timeout)
    if result.returncode != 0:
        raise CaseFailure(
            f"expected acceptance, got exit {result.returncode}\n{result.stderr.strip()}"
        )
    if "error[" in result.stderr:
        raise CaseFailure(f"accepted but emitted an error diagnostic\n{result.stderr.strip()}")

    checks = case.get("ast")
    if not checks:
        return
    out = work / (case["id"].replace("/", "_") + ".json")
    ast = run_driver(
        cephyr,
        ["-std=c11", "--emit-ast=json", str(source), "-o", str(out)],
        work, env, timeout,
    )
    if ast.returncode != 0:
        raise CaseFailure(f"--emit-ast=json failed (exit {ast.returncode})\n{ast.stderr.strip()}")
    try:
        document = json.loads(out.read_text())
    except (OSError, json.JSONDecodeError) as exc:
        raise CaseFailure(f"cannot read AST JSON: {exc}") from exc
    for check in checks:
        actual = walk_json(document, check["path"])
        if actual != check["equals"]:
            raise CaseFailure(
                f"AST check failed at {check['path']}: "
                f"expected {check['equals']!r}, got {actual!r}"
            )


def check_rejected(case: dict, cephyr: Path, work: Path, env: dict[str, str],
                   timeout: float) -> None:
    source = SUITE / case["file"]
    result = run_driver(cephyr, ["-std=c11", "-fsyntax-only", str(source)],
                        work, env, timeout)
    expect = case["expect"]
    if result.returncode == 0:
        raise CaseFailure("expected rejection, but the driver exited 0")
    combined = result.stderr + result.stdout
    code = expect["code"]
    if f"error[{code}]" not in combined:
        raise CaseFailure(
            f"missing diagnostic code error[{code}]\n{combined.strip()}"
        )
    fragment = expect["message"]
    if fragment not in combined:
        raise CaseFailure(
            f"missing diagnostic message fragment {fragment!r}\n{combined.strip()}"
        )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("cephyr", nargs="?", default=None,
                        help="path to the cephyr driver (positional form)")
    parser.add_argument("--cephyr", dest="cephyr_opt", default=None,
                        help=f"path to the cephyr driver (default: {DEFAULT_CEPHYR})")
    parser.add_argument("--filter", action="append", default=[], metavar="SUBSTR",
                        help="run only cases whose id or clause contains SUBSTR")
    parser.add_argument("--list", action="store_true", help="list selected cases and exit")
    parser.add_argument("--verbose", action="store_true", help="print driver output for failures")
    parser.add_argument("--timeout", type=float, default=60.0,
                        help="per-invocation timeout in seconds (default: 60)")
    args = parser.parse_args(argv)

    cephyr = resolve_cephyr(args.cephyr_opt or args.cephyr)
    if not cephyr.is_file():
        print(f"error: cephyr driver not found: {cephyr}", file=sys.stderr)
        return 2

    try:
        manifest = json.loads(MANIFEST.read_text())
    except (OSError, json.JSONDecodeError) as exc:
        print(f"error: cannot read {MANIFEST}: {exc}", file=sys.stderr)
        return 2

    cases = manifest["cases"]
    if args.filter:
        cases = [
            c for c in cases
            if any(f in c["id"] or f in c["clause"] for f in args.filter)
        ]
    if not cases:
        print("error: no cases selected", file=sys.stderr)
        return 2

    if args.list:
        for case in cases:
            print(f"{case['kind']:11s} {case['clause']:20s} {case['id']}")
        return 0

    passed = failed = unsupported = 0
    failures: list[tuple[str, str]] = []

    with tempfile.TemporaryDirectory(prefix="cephyr-c11-conformance-") as directory:
        work = Path(directory)
        env = clean_environment(work)
        for case in cases:
            kind = case["kind"]
            try:
                if kind == "positive":
                    check_positive(case, cephyr, work, env, args.timeout)
                    passed += 1
                    print(f"PASS  {case['id']}  [{case['clause']}]")
                else:
                    check_rejected(case, cephyr, work, env, args.timeout)
                    if kind == "unsupported":
                        unsupported += 1
                        print(f"UNSUPPORTED  {case['id']}  [{case['clause']}]")
                    else:
                        passed += 1
                        print(f"PASS  {case['id']}  [{case['clause']}]")
            except CaseFailure as exc:
                failed += 1
                failures.append((case["id"], str(exc)))
                print(f"FAIL  {case['id']}  [{case['clause']}]")
                if args.verbose:
                    for line in str(exc).splitlines():
                        print(f"      {line}")

    total = len(cases)
    print()
    print(f"{total} cases: {passed} passed, {failed} failed, {unsupported} unsupported")
    if failures:
        print("\nfailures:")
        for case_id, message in failures:
            print(f"  {case_id}: {message.splitlines()[0]}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
