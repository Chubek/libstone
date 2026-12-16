"""ILKERN core kernel: type descriptors and simple type operations."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _make_type(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    typ = as_mapping(data)
    typ.setdefault("name", typ.get("name", payload.get("name", "void")))
    typ.setdefault("shape", typ.get("shape", payload.get("shape", "scalar")))
    typ.setdefault("params", as_mapping(typ.get("params", payload.get("params", {}))))
    return {"type": typ}


def _parse_type(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    raw = data if isinstance(data, str) else as_mapping(data).get("text", "void")
    text = str(raw)
    return {"type": {"name": text.strip(), "shape": "parsed"}}


def _join_types(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    left = as_mapping(data).get("left")
    right = as_mapping(data).get("right")
    if left is None:
        left = payload.get("left")
    if right is None:
        right = payload.get("right")
    left_name = str(as_mapping(left).get("name", "unknown"))
    right_name = str(as_mapping(right).get("name", "unknown"))
    return {"type": {"name": left_name if left_name == right_name else "joined", "left": left_name, "right": right_name}}


def _is_subtype(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    child = as_mapping(data).get("child", as_mapping(data))
    parent = as_mapping(data).get("parent", payload.get("parent"))
    child_name = str(as_mapping(child).get("name", ""))
    parent_name = str(as_mapping(parent).get("name", ""))
    return {"subtype": bool(child_name and parent_name and (child_name == parent_name or parent_name in {"any", "object"}))}


KERNEL = make_kernel(
    "ilkern.core.il_type",
    category="core",
    stage="representation",
    operations=("make_type", "parse_type", "join_types", "is_subtype"),
    input_types=("type_spec", "type_text", "type_pair"),
    output_types=("il_type", "type_relation"),
    description="Create and compare type descriptors without committing to a typed IR dialect.",
    metadata={"dependencies": ["domainlet.fekern.semantic.type_check", "domainlet.langsys.analyzer.type_inference", "domainlet.bekern.layout.block_placement"]},
    executor=dispatched(
        {
            "make_type": _make_type,
            "parse_type": _parse_type,
            "join_types": _join_types,
            "is_subtype": _is_subtype,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
