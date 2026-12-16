"""ILKERN profile kernel: middle-level IR profile."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _apply_mir_profile(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["profile"] = "mir"
    module["level"] = "MIR"
    return {"module": module}


def _project_mir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": as_mapping(data), "projected": "mir"}


def _describe_mir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "mir", "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.profiles.mir_profile",
    category="profile",
    stage="mir",
    operations=("apply_mir_profile", "project_mir", "describe_mir"),
    input_types=("hir_module", "mir_module"),
    output_types=("mir_module",),
    description="Apply a MIR profile with explicit temporaries and CFG blocks.",
    metadata={"dependencies": ["domainlet.langsys.ir.cfg_builder", "domainlet.langsys.ir.ssa_builder"]},
    executor=dispatched(
        {
            "apply_mir_profile": _apply_mir_profile,
            "project_mir": _project_mir,
            "describe_mir": _describe_mir,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
