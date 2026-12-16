"""ILKERN profile kernel: QBE-like minimalist backend profile."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _apply_qbe_profile(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["profile"] = "qbe"
    module["minimal"] = True
    return {"module": module}


def _emit_qbe_ir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    return {"qbe": {"module": module.get("name", "module"), "functions": module.get("functions", [])}}


def _describe_qbe(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "qbe", "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.profiles.qbe_profile",
    category="profile",
    stage="backend",
    operations=("apply_qbe_profile", "emit_qbe_ir", "describe_qbe"),
    input_types=("lir_module", "machine_ir"),
    output_types=("qbe_module", "qbe_ir"),
    description="Project ILKERN modules into a QBE-like small, simple backend profile.",
    metadata={"dependencies": ["domainlet.bekern.isel.instruction_selection", "domainlet.bekern.codegen.assembler_emission"]},
    executor=dispatched(
        {
            "apply_qbe_profile": _apply_qbe_profile,
            "emit_qbe_ir": _emit_qbe_ir,
            "describe_qbe": _describe_qbe,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
