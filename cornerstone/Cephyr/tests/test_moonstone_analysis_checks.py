#!/usr/bin/env python3
"""Adversarial fixtures for the Moonstone definite-null-dereference check.

The check (`cephyr.moonstone.null-deref`) is deliberately incomplete: it only
reports a memory access whose address operand is an SSA value whose unique
definition is `int_to_ptr` of a literal zero (optionally through
copy/sext/zext/trunc).  These fixtures pin down exactly that boundary: every
`must_*` function is undefined behaviour that the check is required to report,
and every `must_not_*` function is either well-defined or outside the modelled
subset and must stay silent.
"""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import textwrap

CODE = "cephyr.moonstone.null-deref"

MUST_TRIGGER = {
    "must_load_zero": "return *(int *)0;",
    "must_store_zero": "*(volatile unsigned char *)0 = 0; return 0;",
    "must_cast_zero": "return *((int *)(long)0);",
    "must_char_zero": "return *(char *)0;",
    "must_double_zero": "return *(double *)0 != 0.0;",
}

MUST_NOT_TRIGGER = {
    # Well-defined: the pointer is not null.
    "must_not_local": "int x = 3; int *p = &x; return *p;",
    "must_not_parameter": "return *p;",
    "must_not_nonzero": "return *(int *)8;",
    "must_not_guarded": "int *p = (int *)0; if (p) return *p; return 0;",
    "must_not_compare": "int *p = (int *)0; return p == 0;",
    "must_not_reassigned": "int x = 1; int *p = (int *)0; p = &x; return *p;",
    "must_not_uninitialised": "int x; return x;",
    # Documented incompleteness: the null flows through a frame slot, which the
    # check does not model.  It must stay silent rather than guess.
    "must_not_slot": "int *p = (int *)0; return *p;",
    # Documented incompleteness: pointer arithmetic is not modelled.
    "must_not_index": "return ((int *)0)[0];",
}


def source(functions):
    lines = []
    for name, body in functions.items():
        parameter = "int *p" if name == "must_not_parameter" else "void"
        lines.append(f"int {name}({parameter}) {{ {body} }}")
    return "\n".join(lines) + "\n"


def has_moonstone(cephyr):
    """True when the driver was built with Moonstone analysis support."""
    env = dict(os.environ, LC_ALL="C")
    env.pop("CEPHYR_CONFIG", None)
    with tempfile.TemporaryDirectory(prefix="cephyr-moonstone-probe-") as scratch:
        source = Path(scratch) / "probe.c"
        source.write_text("int f(void) { return 1; }\n", encoding="utf-8")
        result = subprocess.run(
            [str(cephyr), "--target=x86_64-linux-gnu", "-fsyntax-only",
             "--moonstone-analyze", str(source)],
            cwd=scratch, env=env, text=True, capture_output=True, check=False, timeout=30,
        )
    return "built without Moonstone analysis support" not in result.stderr


def run(cephyr):
    env = dict(os.environ, LC_ALL="C")
    env.pop("CEPHYR_CONFIG", None)
    with tempfile.TemporaryDirectory(prefix="cephyr-moonstone-checks-") as scratch:
        work = Path(scratch)
        env["XDG_CACHE_HOME"] = str(work / "cache")
        common = [str(cephyr), "--target=x86_64-linux-gnu", "-fsyntax-only", "--moonstone-analyze"]

        def compile_c(text, extra=()):
            path = work / "input.c"
            path.write_text(text, encoding="utf-8")
            result = subprocess.run(
                common + list(extra) + [str(path)],
                cwd=work, env=env, text=True, capture_output=True, check=False, timeout=30,
            )
            assert result.returncode == 0, (result.args, result.returncode, result.stderr)
            return result

        # Every must-trigger fixture is reported exactly once, at its own line.
        result = compile_c(source(MUST_TRIGGER))
        reported = [line for line in result.stderr.splitlines() if f"warning[{CODE}]" in line]
        names = [name for name in MUST_TRIGGER
                 if any(f"in '{name}'" in line for line in reported)]
        assert names == list(MUST_TRIGGER), (names, result.stderr)
        assert len(reported) == len(MUST_TRIGGER), result.stderr
        for line in reported:
            assert "Definite null-pointer dereference" in line, line
            assert "Heuristic" not in line, line
        lines = sorted(int(line.rsplit("input.c:", 1)[1].split(":", 1)[0]) for line in reported)
        assert lines == list(range(1, len(MUST_TRIGGER) + 1)), (lines, result.stderr)

        # No must-not-trigger fixture produces the diagnostic.
        result = compile_c(source(MUST_NOT_TRIGGER))
        leaked = [line for line in result.stderr.splitlines() if f"[{CODE}]" in line]
        assert not leaked, leaked
        # The other Moonstone checks still behave as before on these fixtures.
        assert "cephyr.moonstone.chisel.uninitialized" in result.stderr, result.stderr

        # A definite finding is a warning, so -Werror must reject it.
        path = work / "werror.c"
        path.write_text("int f(void) { return *(int *)0; }\n", encoding="utf-8")
        result = subprocess.run(common + ["-Werror", str(path)], cwd=work, env=env,
                                text=True, capture_output=True, check=False, timeout=30)
        assert result.returncode != 0, result
        assert f"[{CODE}]" in result.stderr, result.stderr

        # The diagnostic carries a SARIF rule id and a real source location.
        result = compile_c("int f(void) { return *(int *)0; }\n",
                           ("--diagnostics-format=sarif",))
        entries = json.loads(result.stderr)["runs"][0]["results"]
        site = next(entry for entry in entries if entry["ruleId"] == CODE)
        region = site["locations"][0]["physicalLocation"]["region"]
        assert region["startLine"] == 1, site
        assert site["level"] == "warning", site

        # Without the flag the check never runs.
        path = work / "plain.c"
        path.write_text("int f(void) { return *(int *)0; }\n", encoding="utf-8")
        result = subprocess.run(
            [str(cephyr), "--target=x86_64-linux-gnu", "-fsyntax-only", str(path)],
            cwd=work, env=env, text=True, capture_output=True, check=False, timeout=30,
        )
        assert result.returncode == 0, result
        assert "cephyr.moonstone." not in result.stderr, result.stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("cephyr", type=Path, nargs="?",
                        help="Moonstone-enabled cephyr driver (default: auto-detect)")
    args = parser.parse_args()
    driver = args.cephyr
    if driver is None:
        here = Path(__file__).resolve().parent
        cephyr_dir = here.parent          # cornerstone/Cephyr
        repo_root = cephyr_dir.parent.parent  # repository root
        candidates = [cephyr_dir / "build" / "cephyr"]
        candidates += sorted((repo_root / "build").glob("*/cephyr"))
        found = shutil.which("cephyr")
        if found:
            candidates.insert(0, Path(found))
        driver = next((c for c in candidates
                       if c.is_file() and os.access(c, os.X_OK) and has_moonstone(c)), None)
        if driver is None:
            parser.error("no Moonstone-enabled cephyr driver found; pass one explicitly")
    run(driver.resolve())
    print("moonstone null-deref checks: ok")
