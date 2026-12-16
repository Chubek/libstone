"""ILKERN dialect kernel: composition of multiple dialects into one IL."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.gate.adapter_registry import KERNEL as FEKERN_ADAPTERS
from domainlet.fekern.semantic.module_resolution import KERNEL as FEKERN_MODULES
from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module, walk_instructions
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.core.il_dialect import KERNEL as CORE_DIALECT


def _operations_of(dialect: Mapping[str, Any]) -> dict[str, dict[str, Any]]:
    operations = dialect.get("operations", {})
    if isinstance(operations, Mapping):
        return {str(name): as_mapping(spec) for name, spec in operations.items()}
    table: dict[str, dict[str, Any]] = {}
    for item in as_list(operations):
        spec = as_mapping(item)
        name = str(spec.get("name", spec.get("op", "")))
        if name:
            table[name] = spec
    return table


def _dialect_list(data: Any, payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    request = as_mapping(data)
    dialects = request.get("dialects")
    if isinstance(dialects, list):
        return [as_mapping(item) for item in as_list(dialects)]
    if isinstance(payload.get("dialects"), list):
        return [as_mapping(item) for item in as_list(payload["dialects"])]
    single = request.get("dialect")
    if isinstance(single, Mapping):
        return [as_mapping(single)]
    return []


def _conflicts_of(dialects: list[dict[str, Any]]) -> list[dict[str, Any]]:
    owners: dict[str, list[str]] = {}
    specs: dict[str, dict[str, Any]] = {}
    for dialect in dialects:
        name = str(dialect.get("name", "custom"))
        for op_name, spec in _operations_of(dialect).items():
            owners.setdefault(op_name, []).append(name)
            specs[op_name] = spec
    return [
        {
            "operation": op_name,
            "dialects": sorted(set(owners[op_name])),
            "spec": specs[op_name],
        }
        for op_name, spec in specs.items()
        if len(set(owners[op_name])) > 1
    ]


def _compose_dialects(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialects = _dialect_list(data, payload)
    if not dialects:
        raise ValueError("compose_dialects requires a 'dialects' list")
    conflicts = _conflicts_of(dialects)
    operations: dict[str, dict[str, Any]] = {}
    for dialect in dialects:
        name = str(dialect.get("name", "custom"))
        for op_name, spec in _operations_of(dialect).items():
            qualified = f"{name}.{op_name}"
            operations[qualified] = spec
            if len([d for d in dialects if op_name in _operations_of(d)]) == 1:
                operations.setdefault(op_name, spec)
    composed = {
        "name": "+".join(str(dialect.get("name", "custom")) for dialect in dialects),
        "operations": operations,
        "sources": [str(dialect.get("name", "custom")) for dialect in dialects],
    }
    core_result = CORE_DIALECT.run(
        {"data": composed}, operation="define_dialect"
    )["result"]
    return {"dialect": composed, "conflicts": conflicts, "core_dialect": core_result}


def _merge_operations(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialects = _dialect_list(data, payload)
    if len(dialects) < 2:
        raise ValueError("merge_operations requires at least two dialects")
    merged: dict[str, dict[str, Any]] = {}
    for dialect in dialects:
        for op_name, spec in _operations_of(dialect).items():
            merged[op_name] = spec
    return {
        "operations": merged,
        "total": len(merged),
        "conflicts": _conflicts_of(dialects),
    }


def _resolve_conflicts(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialects = _dialect_list(data, payload)
    strategy = str(payload.get("strategy", "qualify"))
    conflicts = _conflicts_of(dialects)
    resolved: dict[str, dict[str, Any]] = {}
    renames: dict[str, str] = {}
    for dialect in dialects:
        name = str(dialect.get("name", "custom"))
        for op_name, spec in _operations_of(dialect).items():
            conflicting = any(item["operation"] == op_name for item in conflicts)
            if conflicting and strategy == "qualify":
                resolved[f"{name}.{op_name}"] = spec
                renames[f"{name}::{op_name}"] = f"{name}.{op_name}"
            elif conflicting and strategy == "prefer_first":
                resolved.setdefault(op_name, spec)
            else:
                resolved[op_name] = spec
    return {
        "operations": resolved,
        "renames": renames,
        "strategy": strategy,
        "conflicts_resolved": len(conflicts),
    }


def _export_dialect_bundle(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    dialects = _module_dialects(module)
    used: set[str] = set()
    for instruction in walk_instructions(module):
        used.add(str(instruction.get("op", instruction.get("opcode", "nop"))))
    known: set[str] = set()
    for dialect in dialects.values():
        known.update(_operations_of(dialect))
    unresolved = sorted(used - known)
    fekern_result = FEKERN_MODULES.run(
        {"data": {"modules": sorted(dialects), "unresolved": unresolved}},
        operation="validate_input",
    )["result"]
    adapters_result = FEKERN_ADAPTERS.run(
        {"data": {"dialects": sorted(dialects)}}, operation="validate_input"
    )["result"]
    return {
        "bundle": {
            "dialects": {name: sorted(_operations_of(dialect)) for name, dialect in dialects.items()},
            "used_operations": sorted(used),
        },
        "unresolved_references": unresolved,
        "fekern_modules": fekern_result,
        "fekern_adapters": adapters_result,
    }


def _module_dialects(module: Mapping[str, Any]) -> dict[str, dict[str, Any]]:
    dialects: dict[str, dict[str, Any]] = {}
    for item in as_list(module.get("dialects", [])):
        dialect = as_mapping(item)
        dialects[str(dialect.get("name", "custom"))] = dialect
    return dialects


KERNEL = make_kernel(
    "ilkern.dialects.dialect_composition",
    category="dialects",
    stage="development",
    operations=("compose_dialects", "merge_operations", "resolve_conflicts", "export_dialect_bundle"),
    input_types=("dialect_spec", "il_module"),
    output_types=("composed_dialect", "conflict_report", "dialect_bundle"),
    description="Compose several dialects into one IL: merge operations, resolve naming conflicts, export bundles.",
    metadata={
        "dependencies": [
            "domainlet.ilkern.core.il_dialect",
            "domainlet.fekern.gate.adapter_registry",
            "domainlet.fekern.semantic.module_resolution",
        ]
    },
    executor=dispatched(
        {
            "compose_dialects": _compose_dialects,
            "merge_operations": _merge_operations,
            "resolve_conflicts": _resolve_conflicts,
            "export_dialect_bundle": _export_dialect_bundle,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
