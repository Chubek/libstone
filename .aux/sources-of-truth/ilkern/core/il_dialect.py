"""ILKERN core kernel: dialect table and operation registry."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _define_dialect(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialect = as_mapping(data)
    dialect.setdefault("name", dialect.get("name", payload.get("name", "custom")))
    dialect.setdefault("operations", {})
    return {"dialect": dialect}


def _register_operation(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialect = as_mapping(data)
    op = as_mapping(payload.get("operation", payload.get("op", {})))
    op_name = str(op.get("name") or op.get("op") or payload.get("name") or "op")
    dialect.setdefault("operations", {})[op_name] = op
    return {"dialect": dialect}


def _lower_operation(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialect = as_mapping(data)
    operation = payload.get("operation")
    if operation is None and isinstance(payload.get("op"), Mapping):
        operation = payload["op"]
    return {"dialect": dialect.get("name"), "operation": operation, "lowered": True}


def _describe_dialect(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    dialect = as_mapping(data)
    return {"name": dialect.get("name"), "operations": sorted(as_mapping(dialect.get("operations", {})).keys())}


KERNEL = make_kernel(
    "ilkern.core.il_dialect",
    category="core",
    stage="representation",
    operations=("define_dialect", "register_operation", "lower_operation", "describe_dialect"),
    input_types=("dialect_spec", "operation"),
    output_types=("il_dialect", "dialect_descriptor"),
    description="Maintain a dialect registry for MLIR-like multi-dialect IL permutations.",
    metadata={"dependencies": ["domainlet.fekern.gate.adapter_registry", "domainlet.langsys.extcc.xweave", "domainlet.bekern.isel.legalization"]},
    executor=dispatched(
        {
            "define_dialect": _define_dialect,
            "register_operation": _register_operation,
            "lower_operation": _lower_operation,
            "describe_dialect": _describe_dialect,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
