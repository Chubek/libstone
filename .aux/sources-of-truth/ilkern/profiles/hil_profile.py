"""ILKERN profile kernel: high-level IR profile."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _apply_hil_profile(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["profile"] = "hil"
    module["level"] = "HIL"
    return {"module": module}


def _project_hil(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    return {"module": module, "projected": "hil"}


def _describe_hil(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "hil", "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.profiles.hil_profile",
    category="profile",
    stage="hil",
    operations=("apply_hil_profile", "project_hil", "describe_hil"),
    input_types=("il_module", "hir_module"),
    output_types=("hil_module",),
    description="Apply a HIL profile while keeping high-level constructs intact.",
    metadata={"dependencies": ["domainlet.fekern.ast.visitor", "domainlet.langsys.analyzer.type_inference"]},
    executor=dispatched(
        {
            "apply_hil_profile": _apply_hil_profile,
            "project_hil": _project_hil,
            "describe_hil": _describe_hil,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
