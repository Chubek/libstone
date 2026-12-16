"""ILKERN profile kernel: MLIR-like region/dialect profile."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _apply_mlir_profile(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["profile"] = "mlir"
    module.setdefault("dialects", [])
    module.setdefault("regions", [])
    return {"module": module}


def _add_dialect(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    dialect = payload.get("dialect")
    if dialect is not None:
        module.setdefault("dialects", []).append(dialect)
    return {"module": module}


def _lower_region(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": as_mapping(data), "region_lowered": True}


def _describe_mlir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "mlir", "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.profiles.mlir_profile",
    category="profile",
    stage="specialization",
    operations=("apply_mlir_profile", "add_dialect", "lower_region", "describe_mlir"),
    input_types=("il_module", "dialect"),
    output_types=("mlir_module",),
    description="Project ILKERN modules into an MLIR-like multi-region/dialect profile.",
    metadata={"dependencies": ["domainlet.fekern.gate.adapter_registry", "domainlet.langsys.extcc.xweave"]},
    executor=dispatched(
        {
            "apply_mlir_profile": _apply_mlir_profile,
            "add_dialect": _add_dialect,
            "lower_region": _lower_region,
            "describe_mlir": _describe_mlir,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
