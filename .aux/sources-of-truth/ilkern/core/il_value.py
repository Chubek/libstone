"""ILKERN core kernel: SSA value / operand construction."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _make_value(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    value = as_mapping(data)
    value.setdefault("kind", value.get("kind", "value"))
    value.setdefault("name", value.get("name", payload.get("name", "")))
    value.setdefault("type", value.get("type", payload.get("type", "void")))
    value.setdefault("uses", [])
    return {"value": value}


def _bind_type(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    value = as_mapping(data)
    value["type"] = payload.get("type", value.get("type", "void"))
    return {"value": value}


def _remap_value(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    value = as_mapping(data)
    replacements = as_mapping(payload.get("replacements", {}))
    old_name = value.get("name", "")
    value["name"] = replacements.get(old_name, old_name)
    value["kind"] = payload.get("kind", value.get("kind", "value"))
    return {"value": value}


def _describe_value(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    value = as_mapping(data)
    return {"kind": value.get("kind"), "type": value.get("type"), "name": value.get("name"), "uses": len(value.get("uses", []))}


KERNEL = make_kernel(
    "ilkern.core.il_value",
    category="core",
    stage="representation",
    operations=("make_value", "bind_type", "remap_value", "describe_value"),
    input_types=("value_spec", "type"),
    output_types=("il_value", "value_descriptor"),
    description="Construct and retag operands used by HIL/MIR/LIR and SSA-style ILs.",
    metadata={"dependencies": ["domainlet.fekern.ast.schema", "domainlet.langsys.analyzer.type_inference", "domainlet.bekern.layout.block_placement"]},
    executor=dispatched(
        {
            "make_value": _make_value,
            "bind_type": _bind_type,
            "remap_value": _remap_value,
            "describe_value": _describe_value,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
