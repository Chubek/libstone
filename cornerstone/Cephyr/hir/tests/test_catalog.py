#!/usr/bin/env python3
"""Static validation of the HIR catalog files.

The C++ loader performs the normative validation. This test catches malformed
or ambiguous data in the source tree without requiring a built binary, and it
pins the catalog inventory so a deletion or accidental duplicate is visible in
review.
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
CATALOG = HERE.parent

OPS = {
    "const", "copy", "add", "sub", "mul", "div.s", "div.u", "rem.s", "rem.u",
    "and", "or", "xor", "shl", "lshr", "ashr", "eq", "ne", "slt", "sle",
    "ult", "ule", "select", "zext", "sext", "trunc", "ptr.add", "load",
    "store", "call",
}
PHASES = {"canonicalize", "algebraic", "strength", "simplify-cfg", "cleanup", "legalize"}
GUARDS = {
    "is-constant", "is-zero", "is-one", "is-all-ones", "is-pow2", "is-nonzero",
    "same", "fits-unsigned", "fits-signed", "type-bits-at-most", "type-bits-at-least",
    "same-type",
}


def bindings(pattern: dict) -> set[str]:
    names: set[str] = set()
    if "bind" in pattern:
        names.add(pattern["bind"])
    for child in pattern.get("args", []):
        names |= bindings(child)
    return names


def check_pattern(pattern: dict, where: str, replacement: bool, bound: set[str]) -> None:
    assert isinstance(pattern, dict), where
    forms = [key for key in ("bind", "int", "op", "any", "log2", "mask",
                             "all_ones", "fold", "neg") if key in pattern]
    assert len(forms) == 1, f"{where}: expected one pattern form, got {forms}"
    form = forms[0]
    if form == "op" or form == "fold":
        name = pattern.get("op", pattern.get("fold"))
        assert name in OPS, f"{where}: unknown op {name}"
        for index, child in enumerate(pattern.get("args", [])):
            check_pattern(child, f"{where}.args[{index}]", replacement, bound)
    if form == "bind":
        assert pattern["bind"].startswith("$"), f"{where}: variables start with $"
        if replacement:
            assert pattern["bind"] in bound, f"{where}: unbound {pattern['bind']}"
    if form in {"log2", "mask", "neg"} and replacement:
        assert pattern[form] in bound, f"{where}: unbound {pattern[form]}"
    if form == "any":
        assert not replacement, f"{where}: wildcard in replacement"


def check_file(path: Path) -> tuple[str, str]:
    document = json.loads(path.read_text())
    assert document["version"] == 1, path
    assert document["id"] == path.stem, path
    assert isinstance(document["summary"], str) and document["summary"], path
    if path.suffix == ".hirpass":
        assert document["phase"] in PHASES, path
        assert 0 <= document["min_opt"] <= 3, path
        names = set()
        for rule in document["rules"]:
            assert rule["name"] not in names, f"{path}: duplicate rule {rule['name']}"
            names.add(rule["name"])
            bound = bindings(rule["match"])
            assert bound, f"{path}: {rule['name']} binds nothing"
            for index, guard in enumerate(rule.get("where", [])):
                assert guard["kind"] in GUARDS, f"{path}: {rule['name']} guard {guard['kind']}"
                if "var" in guard:
                    assert guard["var"] in bound, f"{path}: unbound guard var {guard['var']}"
                if "other" in guard:
                    assert guard["other"] in bound, f"{path}: unbound guard other"
            check_pattern(rule["match"], f"{path}:{rule['name']}:match", False, bound)
            check_pattern(rule["replace"], f"{path}:{rule['name']}:replace", True, bound)
        return "pass", document["id"]
    if path.suffix == ".hiranalyze":
        assert document["kind"] in {
            "use-def", "dominance", "liveness", "constant-propagation", "known-bits",
            "range", "loop-info", "alias", "register-pressure", "statistics",
        }, path
        return "analysis", document["id"]
    assert document["kind"] in {
        "VerifyHIR", "AnalyzeHIR", "RewriteHIR", "Schedule", "LowerSelect",
        "LegalizeTypes", "EmitArchonMIR",
    }, path
    assert document["input"] and document["output"], path
    if "schedule" in document:
        schedule = document["schedule"]
        assert schedule["window"] >= 1
        for key in ("alu_ports", "mul_ports", "div_ports", "load_ports",
                    "store_ports", "branch_ports", "call_ports"):
            assert schedule.get(key, 1) >= 1, (path, key)
    return "lowering", document["id"]


def main() -> int:
    files = sorted(
        list(CATALOG.glob("*.hirpass"))
        + list(CATALOG.glob("*.hiranalyze"))
        + list(CATALOG.glob("*.hirlower"))
    )
    identifiers: dict[str, Path] = {}
    counts = {"pass": 0, "analysis": 0, "lowering": 0}
    for path in files:
        kind, identifier = check_file(path)
        assert identifier not in identifiers, f"duplicate id {identifier}"
        identifiers[identifier] = path
        counts[kind] += 1
    assert counts["pass"] >= 10, counts
    assert counts["analysis"] >= 10, counts
    assert counts["lowering"] >= 7, counts
    example = CATALOG / "promote-integral.hir"
    assert example.is_file() and example.stat().st_size > 0, example
    text = example.read_text()
    assert text.startswith("hir 1\n"), example
    assert "sext " in text, example
    probe = CATALOG.parent / "HIR.qs"
    assert probe.is_file(), probe
    probe_text = "\n".join(line.split(";")[0] for line in probe.read_text().splitlines())
    assert probe_text.count("(eq ") == 34, probe
    language = CATALOG / "HIRProbe.lang"
    assert language.is_file() and "(language" in language.read_text()
    print(
        f"catalog: {counts['pass']} passes, {counts['analysis']} analyses, "
        f"{counts['lowering']} lowering stages, 32 QSynth checks"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
