"""ILKERN profile kernel: virtual-table construction for OOP IL permutations."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.langsys.generator.vtable import get_advertisement as langsys_vtable_advertisement
from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _build_vtable(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    table = as_mapping(data)
    table.setdefault("class", table.get("class", "Object"))
    table.setdefault("methods", [])
    return {"vtable": table}


def _add_method(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    table = as_mapping(data)
    method = payload.get("method")
    if method is not None:
        table.setdefault("methods", []).append(method)
    return {"vtable": table}


def _emit_virtual_thunk(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    table = as_mapping(data)
    methods = as_list(table.get("methods", []))
    class_name = str(table.get("class", "Object"))
    return {
        "thunk": {
            "kind": "vtable",
            "class": class_name,
            "methods": methods,
            "dispatch": "indirect",
        },
        "langsys_vtable": langsys_vtable_advertisement(),
    }


def _describe_vtable(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    table = as_mapping(data)
    return {"class": table.get("class"), "methods": as_list(table.get("methods", []))}


KERNEL = make_kernel(
    "ilkern.profiles.vtable_profile",
    category="profile",
    stage="specialization",
    operations=("build_vtable", "add_method", "emit_virtual_thunk", "describe_vtable"),
    input_types=("class_table", "method"),
    output_types=("vtable_layout", "virtual_thunk"),
    description="Construct vtable layouts for OOP ILKERN profiles.",
    metadata={"dependencies": ["domainlet.langsys.generator.vtable", "domainlet.langsys.generator.trampoline_gen"]},
    executor=dispatched(
        {
            "build_vtable": _build_vtable,
            "add_method": _add_method,
            "emit_virtual_thunk": _emit_virtual_thunk,
            "describe_vtable": _describe_vtable,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
