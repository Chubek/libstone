#!/usr/bin/env python3
"""Cephyr QA regression matrix.

Runs a configurable matrix of Cephyr test configurations and emits both a
machine-readable JSON document and a human-readable table.

Design rules (see tests/QA_REPORT.md):

* A row is only ever PASS/FAIL if the command was actually executed here.
* A row whose prerequisites are absent is SKIPPED and names the missing
  dependency.  It is never reported as PASS.
* Test failures are attributed to either the environment (missing cross
  toolchain / emulator) or the product (real defect), so that an
  environment gap is never counted as a product regression.

Usage:
    python3 tests/qa_matrix.py --build build/cephyr-profiles-make
    python3 tests/qa_matrix.py --build build/cephyr-profiles-make \
        --debug-build-dir build/cephyr-debug --json-out qa.json
    python3 tests/qa_matrix.py --list
    python3 tests/qa_matrix.py --build build/cephyr-profiles-make --only amd64-release

Exit status: 0 when no row is FAIL, 1 when at least one row is FAIL,
2 on a usage/setup error.
"""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field, asdict
from pathlib import Path

SCHEMA = "cephyr-qa-matrix/1"

# --------------------------------------------------------------------------
# helpers
# --------------------------------------------------------------------------


def which_all(names):
    """Return {name: path-or-None} for every requested executable."""
    return {name: shutil.which(name) for name in names}


def run(cmd, cwd, log_path, timeout, env=None):
    """Execute cmd, tee combined output to log_path, return (rc, output)."""
    log_path = Path(log_path)
    log_path.parent.mkdir(parents=True, exist_ok=True)
    started = time.time()
    try:
        proc = subprocess.run(
            [str(c) for c in cmd],
            cwd=str(cwd) if cwd else None,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=timeout,
            env=env,
            text=True,
            errors="replace",
        )
        rc, output = proc.returncode, proc.stdout or ""
    except subprocess.TimeoutExpired as exc:
        rc = 124
        output = (exc.output or "") if isinstance(exc.output, str) else ""
        output += f"\n[qa_matrix] TIMEOUT after {timeout}s\n"
    except FileNotFoundError as exc:
        rc = 127
        output = f"[qa_matrix] cannot execute {cmd[0]}: {exc}\n"
    duration = time.time() - started
    log_path.write_text(output, encoding="utf-8", errors="replace")
    return rc, output, duration


CTEST_SUMMARY = re.compile(
    r"(?P<pct>\d+)% tests passed, (?P<failed>\d+) tests failed out of (?P<total>\d+)"
)
CTEST_RESULT = re.compile(
    r"^\s*\d+/\d+\s+Test\s+#\d+:\s+(?P<name>\S+)\s+\.*\s+\*\*\*(?P<state>Failed|Timeout|Not Run|Skipped)",
    re.MULTILINE,
)
CTEST_FAILED_LIST = re.compile(r"^\s*\d+\s+-\s+(?P<name>\S+)\s+\((?P<state>[^)]+)\)", re.MULTILINE)

MISSING_TOOL_PATTERNS = [
    re.compile(r"cannot execute '(?P<tool>[^']+)'"),
    re.compile(r"FileNotFoundError: \[Errno 2\] No such file or directory: '(?P<tool>[^']+)'"),
    re.compile(r"(?P<tool>[A-Za-z0-9_.+-]+): command not found"),
    re.compile(r"execvp?[^\n]*'(?P<tool>[^']+)'"),
]
# Tests whose own output does not name the tool they need.  Each entry was
# confirmed by reading the test source; the citation is recorded in the report.
KNOWN_ENV_DEPENDENCIES = {
    "cephyr.c-api": (
        "aarch64-linux-gnu-ld",
        "tests/embedding.c:345 compiles --target=aarch64-linux-gnu assembler input to a shared "
        "object, which needs the AArch64 linker",
    ),
}

INSTALL_DEFECT_PATTERNS = [
    re.compile(r"file INSTALL cannot find\s+\"?[^\"]*(?P<artifact>CMakeRelink\.dir/[^\s\"]+)"),
    re.compile(r"CMakeRelink\.dir/(?P<artifact>[^\s\"]+)"),
]


def parse_ctest(output):
    """Extract counts and per-test failures from ctest output."""
    passed = failed = skipped = total = 0
    m = CTEST_SUMMARY.search(output)
    if m:
        total = int(m.group("total"))
        failed = int(m.group("failed"))
        passed = total - failed
    else:
        # fall back to counting individual result lines
        for line in output.splitlines():
            if re.search(r"Test\s+#\d+:.*\bPassed\b", line):
                passed += 1
            elif "***Failed" in line:
                failed += 1
        total = passed + failed

    failed_tests = {}
    for m in CTEST_FAILED_LIST.finditer(output):
        failed_tests[m.group("name")] = {"state": m.group("state"), "reason": "", "class": "UNCLASSIFIED"}
    for m in CTEST_RESULT.finditer(output):
        if m.group("state") in ("Not Run", "Skipped"):
            skipped += 1
    return {
        "passed": passed,
        "failed": failed,
        "skipped": skipped,
        "total": total,
        "failed_tests": failed_tests,
    }


def parse_junit(path):
    """Return {test_name: failure_text} from a ctest JUnit report."""
    result = {}
    try:
        tree = ET.parse(str(path))
    except Exception:
        return result
    for case in tree.iter("testcase"):
        name = case.get("name") or ""
        chunks = []
        for tag in ("failure", "error"):
            el = case.find(tag)
            if el is not None:
                chunks.append((el.text or "") + "\n" + (el.get("message") or ""))
        out = case.find("system-out")
        if out is not None and out.text:
            chunks.append(out.text)
        if chunks:
            result[name] = "\n".join(chunks)
    return result


def attribute_failures(texts, failed_tests, whole_output=""):
    """Attach a reason and a class (ENVIRONMENT / PRODUCT) to each failure."""
    for name, info in failed_tests.items():
        text = texts.get(name) or whole_output
        found_tools = []
        for pat in MISSING_TOOL_PATTERNS:
            for m in pat.finditer(text):
                t = m.group("tool")
                if t not in found_tools:
                    found_tools.append(t)
        tool = ", ".join(found_tools) if found_tools else None
        artifact = None
        for pat in INSTALL_DEFECT_PATTERNS:
            m = pat.search(text)
            if m:
                artifact = m.group("artifact")
                break
        if tool:
            info["class"] = "ENVIRONMENT"
            info["reason"] = f"missing host tool: {tool}"
            info["missing_dependency"] = tool
        elif artifact:
            info["class"] = "PRODUCT"
            info["reason"] = f"cmake --install cannot find build artifact {artifact}"
            info["missing_dependency"] = artifact
        elif name in KNOWN_ENV_DEPENDENCIES:
            dep, why = KNOWN_ENV_DEPENDENCIES[name]
            info["class"] = "ENVIRONMENT"
            info["reason"] = f"missing host tool: {dep} ({why})"
            info["missing_dependency"] = dep
        else:
            info["class"] = "PRODUCT"
            first = ""
            for line in text.splitlines():
                stripped = line.strip()
                if not stripped or stripped.startswith("The following tests FAILED"):
                    continue
                if re.search(r"error\[|AssertionError|^FAIL:|CHECK failed|^line \d+:", stripped):
                    first = stripped
                    break
            info["reason"] = first or "no diagnostic captured"
    return failed_tests


def classify(failed_tests):
    classes = {v.get("class") for v in failed_tests.values()}
    if not classes:
        return ""
    if classes == {"ENVIRONMENT"}:
        return "ENVIRONMENT"
    if classes == {"PRODUCT"}:
        return "PRODUCT"
    return "MIXED"


def cache_value(build_dir, key):
    cache = Path(build_dir) / "CMakeCache.txt"
    if not cache.is_file():
        return None
    for line in cache.read_text(errors="replace").splitlines():
        if line.startswith(key + ":"):
            return line.split("=", 1)[1]
    return None


# --------------------------------------------------------------------------
# rows
# --------------------------------------------------------------------------


@dataclass
class Row:
    id: str
    configuration: str
    kind: str
    status: str = "PENDING"          # PASS | FAIL | SKIPPED
    failure_class: str = ""           # ENVIRONMENT | PRODUCT | MIXED
    command: str = ""
    exit_code: int | None = None
    passed: int = 0
    failed: int = 0
    skipped: int = 0
    total: int = 0
    skip_reason: str = ""
    missing_dependencies: list = field(default_factory=list)
    failed_tests: dict = field(default_factory=dict)
    log: str = ""
    notes: str = ""
    duration_s: float = 0.0

    def as_dict(self):
        return asdict(self)


def ctest_row(row_id, configuration, build_dir, logs_dir, jobs, timeout, extra_args=(),
              notes="", attribute_rerun=True):
    row = Row(id=row_id, configuration=configuration, kind="ctest", notes=notes)
    build_dir = Path(build_dir)
    if not (build_dir / "CTestTestfile.cmake").is_file():
        row.status = "SKIPPED"
        row.skip_reason = f"no configured CTest build tree at {build_dir}"
        row.missing_dependencies = [str(build_dir / "CTestTestfile.cmake")]
        return row
    log = Path(logs_dir) / f"{row_id}.log"
    junit = Path(logs_dir) / f"{row_id}.junit.xml"
    cmd = ["ctest", "--test-dir", str(build_dir), "--output-on-failure", "-j", str(jobs),
           "--output-junit", str(junit), *extra_args]
    row.command = " ".join(cmd)
    rc, out, dur = run(cmd, None, log, timeout)
    row.exit_code = rc
    row.log = str(log)
    row.duration_s = round(dur, 2)
    counts = parse_ctest(out)
    row.passed, row.failed, row.skipped, row.total = (
        counts["passed"], counts["failed"], counts["skipped"], counts["total"],
    )
    texts = parse_junit(junit)
    if counts["failed_tests"] and attribute_rerun:
        # ctest -jN interleaves output, so re-run each failing test alone to get
        # an unambiguous diagnostic for failure attribution.
        for name in counts["failed_tests"]:
            sub_log = Path(logs_dir) / f"{row_id}.{name}.log"
            _, sub_out, _ = run(
                ["ctest", "--test-dir", str(build_dir), "-R", f"^{re.escape(name)}$",
                 "--output-on-failure"],
                None, sub_log, timeout,
            )
            texts[name] = sub_out
    row.failed_tests = attribute_failures(texts, counts["failed_tests"], out)
    row.failure_class = classify(row.failed_tests)
    if row.total == 0:
        row.status = "SKIPPED"
        row.skip_reason = "ctest registered no tests in this build tree"
        return row
    row.status = "PASS" if (rc == 0 and row.failed == 0) else "FAIL"
    env_only = row.failed_tests and all(v["class"] == "ENVIRONMENT" for v in row.failed_tests.values())
    if row.status == "FAIL" and env_only:
        row.notes = (row.notes + " " if row.notes else "") + (
            "all failures attributed to absent host toolchains; "
            "environment gap, not a product regression"
        )
        row.missing_dependencies = sorted(
            {v.get("missing_dependency") for v in row.failed_tests.values() if v.get("missing_dependency")}
        )
    return row


def install_row(row_id, configuration, build_dir, work_dir, timeout, notes=""):
    row = Row(id=row_id, configuration=configuration, kind="install", notes=notes)
    prefix = Path(work_dir) / "install-prefix"
    cmd = ["cmake", "--install", str(build_dir), "--prefix", str(prefix), "--config", "Release"]
    row.command = " ".join(cmd)
    log = Path(work_dir) / "logs" / f"{row_id}.log"
    rc, out, dur = run(cmd, None, log, timeout)
    row.exit_code = rc
    row.log = str(log)
    row.duration_s = round(dur, 2)
    row.total = 1
    if rc == 0:
        row.passed, row.status = 1, "PASS"
        return row
    row.failed = 1
    row.status = "FAIL"
    failed = attribute_failures({}, {"install": {"state": "Failed", "reason": "", "class": "UNCLASSIFIED"}}, out)
    row.failed_tests = failed
    row.failure_class = classify(failed)
    artifact = failed["install"].get("missing_dependency")
    if artifact:
        row.missing_dependencies = [artifact]
    return row


def skipped_row(row_id, configuration, kind, reason, missing, notes=""):
    return Row(
        id=row_id,
        configuration=configuration,
        kind=kind,
        status="SKIPPED",
        skip_reason=reason,
        missing_dependencies=list(missing),
        notes=notes,
    )


# --------------------------------------------------------------------------
# matrix definition
# --------------------------------------------------------------------------

REQUIRED_CROSS = {
    "aarch64": ["aarch64-linux-gnu-gcc", "aarch64-linux-gnu-ld", "qemu-aarch64"],
    "riscv64": ["riscv64-linux-gnu-gcc", "riscv64-linux-gnu-ld", "qemu-riscv64"],
}


def build_matrix(args):
    build_dir = Path(args.build).resolve()
    work_dir = Path(args.work_dir).resolve() if args.work_dir else build_dir / "qa-matrix"
    logs_dir = Path(args.logs_dir).resolve() if args.logs_dir else work_dir / "logs"
    logs_dir.mkdir(parents=True, exist_ok=True)
    rows = []

    # 1. AMD64 release, optional integrations off (the recorded baseline).
    rows.append(
        ctest_row(
            "amd64-release",
            "AMD64 / Release / tests ON / CEPHYR_ENABLE_MOONSTONE=OFF",
            build_dir, logs_dir, args.jobs, args.timeout,
            notes=(
                f"CMAKE_BUILD_TYPE={cache_value(build_dir, 'CMAKE_BUILD_TYPE')}, "
                f"CEPHYR_ENABLE_MOONSTONE={cache_value(build_dir, 'CEPHYR_ENABLE_MOONSTONE')}, "
                f"CEPHYR_BUILD_TESTS={cache_value(build_dir, 'CEPHYR_BUILD_TESTS')}"
            ),
        )
    )

    # 2. Install/packaging: reproduces the CMakeRelink.dir defect directly.
    rows.append(
        install_row(
            "amd64-release-install",
            "AMD64 / Release / cmake --install into scratch prefix",
            build_dir, work_dir, args.timeout,
            notes="direct reproduction of the cephyr.installed-api failure path",
        )
    )

    # 3. Debug configuration.
    if args.debug_build_dir:
        rows.append(
            ctest_row(
                "amd64-debug",
                "AMD64 / Debug / tests ON",
                Path(args.debug_build_dir).resolve(), logs_dir, args.jobs, args.timeout,
            )
        )
    elif args.configure_debug:
        dbg = work_dir / "debug-build"
        row = Row(id="amd64-debug", configuration="AMD64 / Debug / tests ON", kind="ctest")
        cfg = [
            "cmake", "-S", str(Path(args.source).resolve()), "-B", str(dbg),
            "-DCMAKE_BUILD_TYPE=Debug", "-DLIBSTONE_BUILD_TESTS=ON", "-DCEPHYR_BUILD_TESTS=ON",
        ]
        row.command = " ; ".join(
            [" ".join(cfg), f"cmake --build {dbg} -j {args.jobs}",
             f"ctest --test-dir {dbg} --output-on-failure -j {args.jobs}"]
        )
        rc, out, dur = run(cfg, None, logs_dir / "amd64-debug-configure.log", args.timeout)
        row.duration_s += dur
        if rc != 0:
            row.exit_code, row.status = rc, "FAIL"
            row.notes = "configure failed"
            row.log = str(logs_dir / "amd64-debug-configure.log")
            rows.append(row)
        else:
            rc2, out2, dur2 = run(
                ["cmake", "--build", str(dbg), "-j", str(args.jobs)],
                None, logs_dir / "amd64-debug-build.log", args.timeout,
            )
            row.duration_s += dur2
            if rc2 != 0:
                row.exit_code, row.status = rc2, "FAIL"
                row.notes = "build failed"
                row.log = str(logs_dir / "amd64-debug-build.log")
                rows.append(row)
            else:
                rows.append(
                    ctest_row(
                        "amd64-debug", "AMD64 / Debug / tests ON", dbg, logs_dir,
                        args.jobs, args.timeout, notes="configured and built by qa_matrix --configure-debug",
                    )
                )
    else:
        rows.append(
            skipped_row(
                "amd64-debug",
                "AMD64 / Debug / tests ON",
                "ctest",
                "no Debug build tree supplied; a Debug configure+build is a full rebuild and is "
                "opt-in (pass --debug-build-dir DIR or --configure-debug)",
                ["Debug build tree"],
            )
        )

    # 4/5. Cross-target execution rows.
    tools = which_all(sorted({t for v in REQUIRED_CROSS.values() for t in v}))
    for arch, needed in REQUIRED_CROSS.items():
        missing = [t for t in needed if not tools.get(t)]
        row_id = f"{arch}-cross-exec"
        if missing:
            rows.append(
                skipped_row(
                    row_id,
                    f"{arch} / cross compile + execute",
                    "ctest",
                    "cross toolchain/emulator absent on this host: " + ", ".join(missing),
                    missing,
                )
            )
        else:
            rows.append(
                ctest_row(
                    row_id,
                    f"{arch} / cross compile + execute",
                    build_dir, logs_dir, args.jobs, args.timeout,
                    extra_args=["-R", arch if arch == "aarch64" else "rv64"],
                )
            )

    # 6a. Clean standalone configure: is the recorded build reproducible?
    prebuilt = args.prebuilt_runtime_root or cache_value(build_dir, "CEPHYR_PREBUILT_RUNTIME_ROOT") or ""
    if args.check_clean_configure:
        probe = work_dir / "configure-clean"
        row = Row(
            id="standalone-configure-clean",
            configuration="AMD64 / Release / fresh standalone configure (no prebuilt runtime)",
            kind="configure",
            notes="checks whether a clean configure reproduces the baseline build on this host",
        )
        cmd = ["cmake", "-S", str(Path(args.source).resolve()), "-B", str(probe),
               "-DCMAKE_BUILD_TYPE=Release", "-DCEPHYR_BUILD_TESTS=ON"]
        row.command = " ".join(cmd)
        rc, out, dur = run(cmd, None, logs_dir / "standalone-configure-clean.log", args.timeout)
        row.exit_code, row.duration_s = rc, round(dur, 2)
        row.log = str(logs_dir / "standalone-configure-clean.log")
        row.total = 1
        if rc == 0:
            row.passed, row.status = 1, "PASS"
        else:
            row.failed, row.status = 1, "FAIL"
            m = re.search(r"Packaging (\S+) libc requires (\S+)-gcc", out)
            if m:
                row.failure_class = "ENVIRONMENT"
                row.missing_dependencies = [f"{m.group(2)}-gcc"]
                row.failed_tests = {"configure": {
                    "state": "Failed", "class": "ENVIRONMENT",
                    "reason": f"packaging {m.group(1)} libc requires {m.group(2)}-gcc; "
                              "supply CEPHYR_PREBUILT_RUNTIME_ROOT or CEPHYR_PACKAGE_CC_*",
                    "missing_dependency": f"{m.group(2)}-gcc"}}
            else:
                row.failure_class = "PRODUCT"
                row.failed_tests = {"configure": {
                    "state": "Failed", "class": "PRODUCT",
                    "reason": "configure failed for an unattributed reason"}}
        rows.append(row)
    else:
        rows.append(skipped_row(
            "standalone-configure-clean",
            "AMD64 / Release / fresh standalone configure (no prebuilt runtime)",
            "configure",
            "probe disabled (pass --check-clean-configure)", []))

    # 6b. Optional integration ON in a standalone build: documented hard error.
    if args.check_integration_rejection:
        probe = work_dir / "moonstone-probe"
        row = Row(
            id="integrations-on-standalone",
            configuration="AMD64 / Release / CEPHYR_ENABLE_MOONSTONE=ON (standalone)",
            kind="configure",
            notes="CMakeLists.txt documents that Moonstone requires a LibStone root build",
        )
        cmd = ["cmake", "-S", str(Path(args.source).resolve()), "-B", str(probe),
               "-DCMAKE_BUILD_TYPE=Release", "-DCEPHYR_ENABLE_MOONSTONE=ON"]
        if prebuilt:
            cmd.append(f"-DCEPHYR_PREBUILT_RUNTIME_ROOT={prebuilt}")
            row.notes += f" | CEPHYR_PREBUILT_RUNTIME_ROOT={prebuilt} (from baseline cache)"
        row.command = " ".join(cmd)
        rc, out, dur = run(cmd, None, logs_dir / "integrations-on-standalone.log", args.timeout)
        row.exit_code, row.duration_s = rc, round(dur, 2)
        row.log = str(logs_dir / "integrations-on-standalone.log")
        row.total = 1
        if "CEPHYR_ENABLE_MOONSTONE requires LIBSTONE_BUILD_MOONSTONE" in out:
            row.passed, row.status = 1, "PASS"
            row.notes += " | configure rejected with the documented FATAL_ERROR"
        elif rc == 0:
            row.passed, row.status = 1, "PASS"
            row.notes += " | configure unexpectedly succeeded; Moonstone may now be standalone-capable"
        else:
            row.failed, row.status = 1, "FAIL"
            row.failure_class = "PRODUCT"
            row.failed_tests = {"configure": {
                "state": "Failed", "class": "PRODUCT",
                "reason": "configure failed before reaching the documented Moonstone check"}}
        rows.append(row)
    else:
        rows.append(skipped_row(
            "integrations-on-standalone",
            "AMD64 / Release / CEPHYR_ENABLE_MOONSTONE=ON (standalone)",
            "configure",
            "probe disabled (pass --check-integration-rejection)", []))

    # 7. Optional integration ON through a LibStone root build.
    root_row = None
    for candidate in args.moonstone_build or []:
        cand = Path(candidate).resolve()
        if cache_value(cand, "CEPHYR_ENABLE_MOONSTONE") == "ON":
            root_row = cand
            break
    if root_row is None:
        rows.append(
            skipped_row(
                "integrations-on-root",
                "AMD64 / Release / CEPHYR_ENABLE_MOONSTONE=ON via LibStone root build",
                "ctest",
                "requires a full LibStone root build with -DLIBSTONE_BUILD_MOONSTONE=ON "
                "(not affordable in the QA budget and not present on this host); "
                "pass --moonstone-build DIR to use an existing tree",
                ["LibStone root build with Moonstone"],
            )
        )
    else:
        rows.append(
            ctest_row(
                "integrations-on-root",
                "AMD64 / Release / CEPHYR_ENABLE_MOONSTONE=ON via LibStone root build",
                root_row, logs_dir, args.jobs, args.timeout,
                notes=f"reused pre-existing build tree {root_row}; not freshly configured by QA",
            )
        )

    if args.only:
        wanted = {x.strip() for x in args.only.split(",") if x.strip()}
        rows = [r for r in rows if r.id in wanted]
    return rows, work_dir, logs_dir


# --------------------------------------------------------------------------
# reporting
# --------------------------------------------------------------------------


def print_table(rows):
    head = f"{'row':<28} {'status':<8} {'rc':>4} {'pass':>5} {'fail':>5} {'skip':>5} {'total':>5}  configuration"
    print(head)
    print("-" * len(head))
    for r in rows:
        rc = "" if r.exit_code is None else str(r.exit_code)
        print(
            f"{r.id:<28} {r.status:<8} {rc:>4} {r.passed:>5} {r.failed:>5} {r.skipped:>5} {r.total:>5}  {r.configuration}"
        )
    print()
    for r in rows:
        if r.status == "SKIPPED":
            print(f"SKIPPED {r.id}: {r.skip_reason}")
        elif r.failed_tests:
            for name, info in sorted(r.failed_tests.items()):
                print(f"{r.status:<7} {r.id} :: {name} [{info['class']}] {info['reason']}")
    print()
    fails = [r for r in rows if r.status == "FAIL"]
    skips = [r for r in rows if r.status == "SKIPPED"]
    prod = [r for r in fails if r.failure_class in ("PRODUCT", "MIXED")]
    env = [r for r in fails if r.failure_class == "ENVIRONMENT"]
    print(f"matrix: {len(rows)} rows, {len(rows) - len(fails) - len(skips)} pass, "
          f"{len(fails)} fail ({len(prod)} product, {len(env)} environment-only), {len(skips)} skipped")


def main(argv=None):
    here = Path(__file__).resolve()
    default_source = here.parent.parent

    ap = argparse.ArgumentParser(description="Cephyr QA regression matrix")
    ap.add_argument("--build", required=False, help="existing CTest build directory (AMD64 release baseline)")
    ap.add_argument("--source", default=str(default_source), help="Cephyr source directory")
    ap.add_argument("--configuration", default="", help="free-form label recorded in the JSON output")
    ap.add_argument("--debug-build-dir", default="", help="existing Debug build tree")
    ap.add_argument("--configure-debug", action="store_true", help="configure+build a Debug tree (expensive)")
    ap.add_argument("--moonstone-build", action="append", default=[], help="existing Moonstone-enabled build tree")
    ap.add_argument("--check-integration-rejection", action="store_true",
                    help="probe the documented standalone+Moonstone configure rejection")
    ap.add_argument("--check-clean-configure", action="store_true",
                    help="probe whether a clean standalone configure succeeds on this host")
    ap.add_argument("--prebuilt-runtime-root", default="",
                    help="CEPHYR_PREBUILT_RUNTIME_ROOT used by the baseline build")
    ap.add_argument("--work-dir", default="", help="scratch dir (default <build>/qa-matrix)")
    ap.add_argument("--logs-dir", default="", help="log dir (default <work-dir>/logs)")
    ap.add_argument("--json-out", default="", help="JSON output path (default <work-dir>/qa_matrix.json)")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--timeout", type=int, default=1800, help="per-command timeout in seconds")
    ap.add_argument("--only", default="", help="comma separated row ids to run")
    ap.add_argument("--list", action="store_true", help="list row ids and exit")
    args = ap.parse_args(argv)

    if args.list:
        for rid in ("amd64-release", "amd64-release-install", "amd64-debug",
                    "aarch64-cross-exec", "riscv64-cross-exec",
                    "standalone-configure-clean", "integrations-on-standalone",
                    "integrations-on-root"):
            print(rid)
        return 0

    if not args.build:
        ap.error("--build is required (or use --list)")

    build_dir = Path(args.build).resolve()
    if not build_dir.is_dir():
        print(f"qa_matrix: build directory not found: {build_dir}", file=sys.stderr)
        return 2

    rows, work_dir, logs_dir = build_matrix(args)

    doc = {
        "schema": SCHEMA,
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "host": {
            "platform": platform.platform(),
            "machine": platform.machine(),
            "python": platform.python_version(),
        },
        "build_dir": str(build_dir),
        "configuration_label": args.configuration,
        "rows": [r.as_dict() for r in rows],
        "summary": {
            "rows": len(rows),
            "pass": sum(1 for r in rows if r.status == "PASS"),
            "fail": sum(1 for r in rows if r.status == "FAIL"),
            "skipped": sum(1 for r in rows if r.status == "SKIPPED"),
            "tests_passed": sum(r.passed for r in rows),
            "tests_failed": sum(r.failed for r in rows),
            "tests_skipped": sum(r.skipped for r in rows),
            "rows_fail_product": sum(1 for r in rows if r.failure_class in ("PRODUCT", "MIXED")),
            "rows_fail_environment": sum(1 for r in rows if r.failure_class == "ENVIRONMENT"),
        },
    }
    json_out = Path(args.json_out) if args.json_out else work_dir / "qa_matrix.json"
    json_out.parent.mkdir(parents=True, exist_ok=True)
    json_out.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")

    print_table(rows)
    print(f"json: {json_out}")
    print(f"logs: {logs_dir}")

    return 1 if doc["summary"]["fail"] else 0


if __name__ == "__main__":
    sys.exit(main())
