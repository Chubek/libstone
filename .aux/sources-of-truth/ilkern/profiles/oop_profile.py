"""ILKERN profile kernel: OOP virtual-dispatch and object-model traits."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _apply_oop_profile(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["profile"] = "oop"
    module.setdefault("classes", [])
    module.setdefault("vtables", [])
    return {"module": module}


def _lower_method_dispatch(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["dispatch"] = "vtable"
    return {"module": module}


def _lower_vtable(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module.setdefault("vtables", [])
    return {"module": module}


def _describe_oop(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "oop", "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.profiles.oop_profile",
    category="profile",
    stage="specialization",
    operations=("apply_oop_profile", "lower_method_dispatch", "lower_vtable", "describe_oop"),
    input_types=("il_module", "class_table"),
    output_types=("oop_module",),
    description="Specialize ILKERN modules with OOP class, vtable, and virtual-dispatch annotations.",
    metadata={"dependencies": ["domainlet.langsys.generator.vtable", "domainlet.langsys.generator.trampoline_gen"]},
    executor=dispatched(
        {
            "apply_oop_profile": _apply_oop_profile,
            "lower_method_dispatch": _lower_method_dispatch,
            "lower_vtable": _lower_vtable,
            "describe_oop": _describe_oop,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
