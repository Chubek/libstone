"""Serializable target configuration shared by every arch_bridge caller.

The catalog selects kernels; it does not claim that a platform ABI is
implemented merely because a triple can be parsed.
"""

from __future__ import annotations

import json
import re
from copy import deepcopy
from pathlib import Path
from typing import Any, Mapping

from domainlet.bekern.arch._arch_specs import get_arch_spec
from domainlet.ilkern._kernelkit import IlkernInputError

_TOKEN = re.compile(r"^[a-z0-9_+.]+$")
_SYSTEMS = {"linux", "windows", "darwin", "freebsd", "netbsd", "openbsd",
            "none", "unknown", "elf", "wasi", "solaris", "cuda", "amdhsa"}


def parse_target(value: str) -> dict[str, str]:
    """Parse an architecture or arch-vendor-os[-environment] selector.

    Also accept the arch-os-environment spelling already used by DomIL.
    No field is inferred from the machine running the compiler.
    """
    if not isinstance(value, str) or not value or value != value.strip():
        raise IlkernInputError("target must be a non-empty string without surrounding whitespace")
    parts = value.lower().split("-")
    if len(parts) not in (1, 2, 3, 4) or not all(_TOKEN.fullmatch(p) for p in parts):
        raise IlkernInputError("expected architecture or arch-vendor-os[-environment] target")
    arch = parts[0]
    vendor, system, environment = "unknown", "unknown", ""
    if len(parts) == 2:
        if parts[1] not in _SYSTEMS:
            raise IlkernInputError("two-component target must be arch-os")
        system = parts[1]
    elif len(parts) == 3:
        if parts[1] in _SYSTEMS - {"unknown"}:
            system, environment = parts[1:]
        else:
            vendor, system = parts[1:]
    elif len(parts) == 4:
        vendor, system, environment = parts[1:]
    triple = "-".join((arch, vendor, system))
    if environment:
        triple += "-" + environment
    return {"arch": arch, "vendor": vendor, "os": system,
            "environment": environment, "triple": triple if len(parts) > 1 else ""}


def load_targets(source: Any = None) -> dict[str, Any]:
    """Load a version-1 JSON catalog (path or mapping), with defensive copies."""
    if source is None:
        source = Path(__file__).with_name("targets.json")
    if isinstance(source, (str, Path)):
        try:
            source = json.loads(Path(source).read_text(encoding="utf-8"))
        except (OSError, ValueError) as exc:
            raise IlkernInputError(f"cannot load target catalog: {exc}") from exc
    if not isinstance(source, Mapping) or source.get("version") != 1:
        raise IlkernInputError("target catalog requires version: 1")
    records = source.get("targets")
    if not isinstance(records, list):
        raise IlkernInputError("target catalog requires a targets array")
    names: set[str] = set()
    for record in records:
        if not isinstance(record, Mapping):
            raise IlkernInputError("target definition must be an object")
        name, arch = record.get("name"), record.get("arch")
        if not isinstance(name, str) or not name or name != name.lower() or name != name.strip():
            raise IlkernInputError("target name must be a non-empty lowercase string")
        if not isinstance(arch, str) or not arch or "-" in arch:
            raise IlkernInputError(f"target {name!r} requires an architecture")
        parse_target(arch)
        if "triple" in record:
            if not parse_target(record["triple"])["triple"]:
                raise IlkernInputError(f"target {name!r}: triple requires platform components")
        if name in names:
            raise IlkernInputError(f"duplicate target name {name!r}")
        names.add(name)
        triples = record.get("triples", [])
        if not isinstance(triples, list):
            raise IlkernInputError(f"target {name!r}: triples must be an array")
        for triple in triples:
            parse_target(triple)
        kernels = record.get("kernels")
        if kernels is not None and (not isinstance(kernels, list) or not kernels or
                not all(isinstance(k, str) and re.fullmatch(r"[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*", k)
                        for k in kernels)):
            raise IlkernInputError(f"target {name!r}: kernels must be a non-empty array of module names")
        if not isinstance(record.get("options", {}), Mapping):
            raise IlkernInputError(f"target {name!r}: options must be an object")
    try:
        return json.loads(json.dumps(dict(source), allow_nan=False))
    except (TypeError, ValueError) as exc:
        raise IlkernInputError("target catalog must contain JSON values") from exc


def target_catalog(custom: Any = None) -> dict[str, Any]:
    """Merge explicitly supplied definitions over the shipped architecture inventory."""
    builtin = load_targets()
    if custom is None:
        return builtin
    records = {r["name"]: r for r in builtin["targets"]}
    for record in load_targets(custom)["targets"]:
        records.pop(record["name"], None)
        records[record["name"]] = record
    return {"version": 1, "targets": list(records.values())}


def resolve_target(selector: str, catalog: Mapping[str, Any]) -> dict[str, Any]:
    """Resolve names and triples against backend architecture facts."""
    records = catalog["targets"]
    named = next((r for r in records if r["name"] == selector.lower()), None)
    # Named custom targets need not themselves be triples.
    if named:
        spelling = named.get("triple", named["arch"])
        if "triple" not in named and len(selector.split("-")) in (3, 4):
            first = selector.split("-", 1)[0]
            try:
                same_arch = get_arch_spec(first) == get_arch_spec(named["arch"])
            except KeyError:
                same_arch = first == named["arch"]
            if same_arch:
                spelling = selector
        parsed = parse_target(spelling)
    else:
        parsed = parse_target(selector)
    record = named
    if record is None:
        for candidate in reversed(records):
            aliases = candidate.get("triples", []) + ([candidate["triple"]] if "triple" in candidate else [])
            if any(selector.lower() == t.lower() or
                   (parsed["triple"] and parse_target(t)["triple"] == parsed["triple"])
                   for t in aliases):
                record = candidate
                break
    if record is None:
        try:
            spec = get_arch_spec(parsed["arch"])
        except KeyError:
            spec = None
        for candidate in records:
            # An unrelated named board must never become the default for its
            # architecture. Custom triples are selected explicitly above.
            if candidate["name"] != candidate["arch"]:
                continue
            try:
                same_arch = spec is not None and get_arch_spec(candidate["arch"]) == spec
            except KeyError:
                same_arch = False
            if candidate["arch"] == parsed["arch"] or same_arch or any(
                    parse_target(t)["arch"] == parsed["arch"] for t in candidate.get("triples", [])):
                record = candidate
                break
    if record is None:
        raise IlkernInputError(f"unknown target {selector!r}")
    result = deepcopy(dict(record))
    result.update(parsed)
    result["arch"] = record["arch"]
    result["selector"] = selector
    return result
