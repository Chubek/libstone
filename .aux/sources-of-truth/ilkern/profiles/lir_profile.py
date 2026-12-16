"""ILKERN profile kernel: low-level IR profile."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _apply_lir_profile(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["profile"] = "lir"
    module["level"] = "LIR"
    return {"module": module}


def _project_lir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": as_mapping(data), "projected": "lir"}


def _describe_lir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "lir", "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.profiles.lir_profile",
    category="profile",
    stage="lir",
    operations=("apply_lir_profile", "project_lir", "describe_lir"),
    input_types=("mir_module", "lir_module"),
    output_types=("lir_module",),
    description="Apply a low-level profile with machine-oriented register-like names.",
    metadata={"dependencies": ["domainlet.langsys.ir.phi_elimination", "domainlet.bekern.regalloc.live_interval"]},
    executor=dispatched(
        {
            "apply_lir_profile": _apply_lir_profile,
            "project_lir": _project_lir,
            "describe_lir": _describe_lir,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
