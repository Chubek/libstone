"""BFD-style target, object, section, and symbol helpers for BEKERN arch kernels."""

from __future__ import annotations

from copy import deepcopy
from typing import Any, Mapping

from domainlet.bekern.arch._binformat_facts import BINFORMAT_SPECS


def _bfd_name(arch: str, container: str, spec: Mapping[str, Any]) -> str:
    if container == "elf":
        elf = spec.get("elf", {})
        bits = "64" if str(elf.get("class", "ELF64")).endswith("64") else "32"
        endian = "big" if "big" in str(elf.get("endianness", "")).lower() else "little"
        arch_name = {"amd64": "x86-64", "aarch64": "aarch64", "arm32": "arm", "riscv64": "riscv", "bpf": "bpf"}.get(arch, arch)
        return f"elf{bits}-{endian}{arch_name}"
    if container == "pe":
        return f"pei-{arch}"
    if container == "mach-o":
        return f"mach-o-{arch}"
    return f"{container}-{arch}"


def target_records() -> list[dict[str, Any]]:
    records = []
    for arch, spec in sorted(BINFORMAT_SPECS.items()):
        containers = spec.get("containers", [spec.get("native_container", "elf")])
        for container in containers:
            name = _bfd_name(arch, str(container), spec)
            records.append(
                {
                    "name": name,
                    "arch": arch,
                    "container": container,
                    "native": container == spec.get("native_container"),
                    "machine": spec.get(str(container).replace("-", "_"), spec.get("elf", {})).get("machine"),
                }
            )
    return records


def select_target(payload: Mapping[str, Any]) -> dict[str, Any]:
    requested = str(payload.get("target", payload.get("bfd_target", ""))).lower()
    arch = str(payload.get("arch", payload.get("architecture", ""))).lower()
    container = str(payload.get("container", payload.get("format", ""))).lower()
    for record in target_records():
        if requested and requested in {record["name"].lower(), record["arch"].lower()}:
            return dict(record)
        if arch and arch == record["arch"].lower() and (not container or container == str(record["container"]).lower()):
            return dict(record)
    if arch in BINFORMAT_SPECS:
        native = str(BINFORMAT_SPECS[arch].get("native_container", "elf"))
        return select_target({"arch": arch, "container": native})
    raise KeyError(f"unknown BFD target: {requested or arch or container}")


def section_plan(payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    target = select_target(payload)
    spec = BINFORMAT_SPECS.get(target["arch"], {})
    requested = payload.get("sections", spec.get("sections", (".text", ".data", ".bss")))
    sections = []
    for index, item in enumerate(requested if isinstance(requested, list | tuple) else [requested]):
        section = dict(item) if isinstance(item, Mapping) else {"name": str(item)}
        section.setdefault("index", index)
        section.setdefault("alignment", 16 if section["name"] == ".text" else 8)
        section.setdefault("flags", "alloc+exec" if section["name"] == ".text" else "alloc")
        sections.append(section)
    return sections


def relocation_plan(payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    target = select_target(payload)
    spec = BINFORMAT_SPECS.get(target["arch"], {})
    known = list(spec.get("relocations", ()))
    raw_items = payload.get("relocations", [])
    relocations = []
    for index, item in enumerate(raw_items if isinstance(raw_items, list | tuple) else [raw_items]):
        record = dict(item) if isinstance(item, Mapping) else {"type": str(item)}
        record.setdefault("index", index)
        record.setdefault("section", ".text")
        record.setdefault("offset", 0)
        record.setdefault("type", known[0].split()[0] if known else "R_ABS")
        relocations.append(record)
    return relocations


def symbol_index(payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    raw_items = payload.get("symbols", [])
    symbols = []
    for index, item in enumerate(raw_items if isinstance(raw_items, list | tuple) else [raw_items]):
        symbol = dict(item) if isinstance(item, Mapping) else {"name": str(item)}
        symbol.setdefault("index", index)
        symbol.setdefault("binding", "local")
        symbol.setdefault("section", ".text")
        symbol.setdefault("value", 0)
        symbols.append(symbol)
    return symbols


def object_descriptor(payload: Mapping[str, Any]) -> dict[str, Any]:
    target = select_target(payload)
    return {
        "target": target,
        "sections": section_plan(payload),
        "relocations": relocation_plan(payload),
        "symbols": symbol_index(payload),
        "endianness": payload.get("endianness", "little"),
        "format": target["container"],
    }


def copy_jsonish(value: Any) -> Any:
    return deepcopy(value)
