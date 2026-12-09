#!/usr/bin/env python3
"""Dependency-free Lua 5.4 differential runner for CCAMR.

Two modes:

  corpus (default)   Run tests/conformance/corpus/*.lua against a reference
                     interpreter and the CCAMR conformance driver.
  upstream           Run a manifest of files from a user-supplied, legally
                     obtained Lua 5.4 official test suite (never vendored).

Corpus directives (first lines of a file):

  -- ccamr-eval: EXPR          Evaluate EXPR and print its result (single-value
                               expressions only; use a script for multi-result tests).
  -- ccamr-stderr: CLASS       Assert the expected stderr class (syntax,
                               runtime, limit, io, unsupported, none).
  -- ccamr-profile: io        Enable the suite-profile host capabilities.
  -- ccamr-sort-lines: 1       Sort output lines before comparing. Use this
                               only when Lua permits any order (table
                               iteration); never to hide deterministic bugs.

Comparison: exact normalized stdout, exact exit status, and equal stderr
class. Pointer-valued output (`table: 0x...`) and raw addresses are
normalized so results are deterministic. Programs that are expected to fail
with a documented unsupported feature are listed, one per line as
`NAME.lua REASON`, in `corpus/SKIP.txt`; they are reported and counted as
SKIP but never as PASS. A SKIP entry without a reason, without a matching
program, or duplicated is a configuration failure.

Exit codes: 0 pass, 1 failure, 2 usage/configuration error, 77 explicit skip
(no reference interpreter or no passing optional upstream tests). CTest maps 77
to SKIP so a missing reference is never reported as a pass.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

EVAL_PREFIX = "-- ccamr-eval:"
STDERR_PREFIX = "-- ccamr-stderr:"
SORT_PREFIX = "-- ccamr-sort-lines:"
PROFILE_PREFIX = "-- ccamr-profile:"
SKIP_CODE = 77


def find_reference_lua():
    env = os.environ.get("LUA54")
    if env:
        if os.path.isfile(env) and os.access(env, os.X_OK):
            return env
        print("warning: LUA54={!r} is not an executable; ignoring".format(env))
    return shutil.which("lua5.4")


def run(command, timeout):
    try:
        return subprocess.run(
            command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, timeout=timeout, check=False)
    except subprocess.TimeoutExpired:
        return None
    except OSError as error:
        print("error: cannot run {}: {}".format(command, error))
        return None


def read_directives(path):
    """Returns (expression, expected_stderr_class, sort_lines) or raises OSError."""
    expression = ""
    expected = None
    sort_lines = False
    profile = None
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for _ in range(8):
            line = handle.readline()
            if not line:
                break
            stripped = line.strip()
            if stripped.startswith(EVAL_PREFIX):
                expression = stripped[len(EVAL_PREFIX):].strip()
            elif stripped.startswith(STDERR_PREFIX):
                expected = stripped[len(STDERR_PREFIX):].strip().lower()
            elif stripped.startswith(PROFILE_PREFIX):
                profile = stripped[len(PROFILE_PREFIX):].strip()
                if profile != "io":
                    raise ValueError("unknown corpus profile: {}".format(profile))
            elif stripped.startswith(SORT_PREFIX):
                sort_lines = stripped[len(SORT_PREFIX):].strip().lower() in (
                    "1", "true", "yes", "on")
            elif stripped and not stripped.startswith("--"):
                break
    return expression, expected, sort_lines, profile


def read_skips(corpus):
    """Returns {program_name: reason}. Raises ValueError on a malformed entry."""
    path = os.path.join(corpus, "SKIP.txt")
    if not os.path.exists(path):
        return {}
    skips = {}
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        for number, raw in enumerate(handle, 1):
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            parts = line.split(None, 1)
            name = parts[0]
            reason = parts[1].strip() if len(parts) == 2 else ""
            if not name.endswith(".lua"):
                raise ValueError("{}:{}: expected 'NAME.lua REASON'".format(path, number))
            if not reason:
                raise ValueError("{}:{}: {} has no reason".format(path, number, name))
            if name in skips:
                raise ValueError("{}:{}: duplicate skip entry {}".format(path, number, name))
            if not os.path.isfile(os.path.join(corpus, name)):
                raise ValueError("{}:{}: skip entry {} has no corpus program".format(
                    path, number, name))
            skips[name] = reason
    return skips


ADDRESS = re.compile(r"0x[0-9a-fA-F]+")
OBJECT = re.compile(r"\b(table|function|thread|userdata):\s*0x[0-9a-fA-F]+")


def normalize_output(text, sort_lines=False):
    text = text.replace("\r\n", "\n")
    text = OBJECT.sub(r"<\1>", text)
    text = ADDRESS.sub("0xADDR", text)
    if sort_lines:
        lines = text.split("\n")
        if lines and lines[-1] == "":
            lines.pop()
        text = "\n".join(sorted(lines)) + ("\n" if lines else "")
    return text


def stderr_class(text):
    lowered = text.lower()
    if not lowered.strip():
        return "none"
    if "unsupported" in lowered or "not implemented" in lowered:
        return "unsupported"
    if "limit" in lowered:
        return "limit"
    if "cannot open" in lowered or "no such file" in lowered:
        return "io"
    if ("syntax" in lowered or "unexpected" in lowered or "unterminated" in lowered
            or "malformed number" in lowered or "near" in lowered):
        return "syntax"
    if ("attempt to" in lowered or "bad argument" in lowered or "error" in lowered
            or "nil value" in lowered):
        return "runtime"
    return "other"


def compare(name, reference, candidate, expected_stderr, sort_lines=False):
    ref_out = normalize_output(reference.stdout.decode("utf-8", "replace"), sort_lines)
    cand_out = normalize_output(candidate.stdout.decode("utf-8", "replace"), sort_lines)
    ref_err = reference.stderr.decode("utf-8", "replace")
    cand_err = candidate.stderr.decode("utf-8", "replace")
    ref_class = stderr_class(ref_err)
    cand_class = stderr_class(cand_err)
    problems = []
    if reference.returncode != candidate.returncode:
        problems.append("exit status: reference {} != ccamr {}".format(
            reference.returncode, candidate.returncode))
    if ref_out != cand_out:
        problems.append("stdout differs:\n    reference={!r}\n    ccamr    ={!r}".format(
            ref_out, cand_out))
    if ref_class != cand_class:
        problems.append("stderr class: reference {} != ccamr {}".format(
            ref_class, cand_class))
    if expected_stderr is not None and cand_class != expected_stderr:
        problems.append("stderr class: expected {} != ccamr {}".format(
            expected_stderr, cand_class))
    if problems:
        detail = "\n  ".join(problems)
        if cand_err.strip():
            detail += "\n  ccamr stderr: " + cand_err.strip().splitlines()[0]
        if ref_err.strip():
            detail += "\n  reference stderr: " + ref_err.strip().splitlines()[0]
        return False, detail
    return True, ""


def execute_pair(lua, ccamr, path, expression, timeout, profile=None):
    command = [ccamr]
    oracle = [lua]
    if profile == "modules":
        command.append("--allow-modules")
    elif profile == "io":
        command.append("--suite-profile")
    elif profile == "portable":
        command.append("--suite-profile")
        oracle.extend(["-e", "_U=true; _port=true; _soft=true"])
    if expression:
        reference = run(oracle + ["-e", "print(" + expression + ")"], timeout)
        candidate = run(command + ["-e", expression], timeout)
    else:
        reference = run(oracle + [path], timeout)
        candidate = run(command + [path], timeout)
    return reference, candidate


def report_reference(lua, timeout):
    version = run([lua, "-v"], timeout)
    if version is not None:
        banner = (version.stderr or version.stdout).decode("utf-8", "replace").strip()
        if banner:
            print("reference: " + banner)


def run_corpus(args, lua):
    corpus = args.corpus
    if not os.path.isdir(corpus):
        print("FAIL: corpus directory not found: {}".format(corpus))
        return 2
    files = sorted(name for name in os.listdir(corpus)
                   if name.endswith(".lua") and name != "SKIP.txt")
    if not files:
        print("FAIL: corpus is empty: {}".format(corpus))
        return 1
    try:
        skips = read_skips(corpus)
    except (OSError, ValueError) as error:
        print("FAIL: bad skip file: {}".format(error))
        return 2
    runnable = [name for name in files if name not in skips]
    print("corpus: {} program(s) in {} ({} runnable, {} skipped)".format(
        len(files), corpus, len(runnable), len(skips)))
    if not runnable:
        print("FAIL: every corpus program is skipped; nothing is verified")
        return 1

    failures = []
    passed = 0
    for name in files:
        if name in skips:
            print("{}: SKIP ({})".format(name, skips[name]))
            continue
        path = os.path.join(corpus, name)
        try:
            expression, expected, sort_lines, profile = read_directives(path)
        except (OSError, ValueError) as error:
            failures.append((name, "cannot read corpus program: {}".format(error)))
            print("{}: FAIL".format(name))
            continue
        reference, candidate = execute_pair(lua, args.ccamr, path, expression, args.timeout, profile)
        if reference is None or candidate is None:
            failures.append((name, "timeout or spawn failure"))
            print("{}: FAIL".format(name))
            continue
        ok, detail = compare(name, reference, candidate, expected, sort_lines)
        print("{}: {}".format(name, "PASS" if ok else "FAIL"))
        if ok:
            passed += 1
        else:
            failures.append((name, detail))

    counts = "{} passed, {} skipped, {} failed ({} total)".format(
        passed, len(skips), len(failures), len(files))
    if failures:
        print("\nconformance failures ({}):".format(counts))
        for name, detail in failures:
            print("  {}: {}".format(name, detail))
        return 1
    print("conformance passed: {} against {}".format(counts, lua))
    return 0


def read_manifest(path):
    entries = []
    with open(path, "r", encoding="utf-8") as handle:
        for number, line in enumerate(handle, 1):
            line = line.strip()
            if line and not line.startswith("#"):
                parts = line.split()
                if parts[1:] not in ([], ["modules"], ["portable"]):
                    raise ValueError("{}:{}: expected NAME.lua [modules|portable]".format(path, number))
                entries.append((parts[0], parts[1] if len(parts) == 2 else None))
    return entries


def run_upstream(args, lua):
    directory = args.upstream
    if not os.path.isdir(directory):
        print("SKIP: upstream Lua test directory not found: {}".format(directory))
        return SKIP_CODE
    try:
        entries = read_manifest(args.manifest)
    except (OSError, ValueError) as error:
        print("FAIL: cannot read upstream manifest {}: {}".format(args.manifest, error))
        return 2
    if not entries:
        print("SKIP: upstream manifest lists no promoted files: {}".format(args.manifest))
        return SKIP_CODE

    present = 0
    passed = 0
    skipped = 0
    failures = []
    for entry, profile in entries:
        path = os.path.join(directory, entry)
        if not os.path.isfile(path):
            print("{}: SKIP (not present in this suite copy)".format(entry))
            skipped += 1
            continue
        present += 1
        reference, candidate = execute_pair(lua, args.ccamr, path, "", args.timeout, profile)
        if reference is None or candidate is None:
            failures.append((entry, "timeout or spawn failure"))
            print("{}: FAIL".format(entry))
            continue
        cand_err = candidate.stderr.decode("utf-8", "replace")
        if stderr_class(cand_err) == "unsupported":
            # Documented skip semantics: the upstream test needs a facility
            # CCAMR explicitly reports as unsupported.
            print("{}: SKIP (CCAMR reports unsupported)".format(entry))
            skipped += 1
            continue
        ok, detail = compare(entry, reference, candidate, None)
        if reference.returncode or candidate.returncode:
            ok = False
            detail = detail or "upstream script did not complete successfully"
        print("{}: {}".format(entry, "PASS" if ok else "FAIL"))
        if ok:
            passed += 1
        else:
            failures.append((entry, detail))

    counts = "{} passed, {} skipped, {} failed ({} listed)".format(
        passed, skipped, len(failures), len(entries))
    if present == 0:
        print("SKIP: no manifest file exists in {} (supply the official suite)".format(directory))
        return SKIP_CODE
    if failures:
        print("\nupstream failures ({}):".format(counts))
        for name, detail in failures:
            print("  {}: {}".format(name, detail))
        return 1
    if passed == 0:
        print("SKIP: no upstream test passed ({})".format(counts))
        return SKIP_CODE
    print("upstream differential passed: {}".format(counts))
    return 0


def main():
    parser = argparse.ArgumentParser(description="Lua 5.4 differential conformance runner")
    parser.add_argument("--ccamr", help="path to the ccamr conformance driver (or CCAMR_CLI)")
    parser.add_argument("--corpus", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "corpus"))
    parser.add_argument("--upstream", help="path to a legally obtained Lua 5.4 test suite")
    parser.add_argument("--manifest", help="manifest of upstream files to run")
    parser.add_argument("--timeout", type=float, default=10.0)
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()

    lua = find_reference_lua()
    if lua is None:
        print("SKIP: no reference lua5.4 found (set LUA54 to an executable or put lua5.4 on PATH)")
        return SKIP_CODE
    args.ccamr = args.ccamr or os.environ.get("CCAMR_CLI") or shutil.which("ccamr")
    if not args.ccamr or not os.path.isfile(args.ccamr) or not os.access(args.ccamr, os.X_OK):
        print("FAIL: no CCAMR conformance driver found (pass --ccamr PATH or set CCAMR_CLI)")
        return 2

    report_reference(lua, args.timeout)
    if args.upstream:
        if not args.manifest:
            print("FAIL: --upstream requires --manifest")
            return 2
        return run_upstream(args, lua)
    return run_corpus(args, lua)


if __name__ == "__main__":
    sys.exit(main())
