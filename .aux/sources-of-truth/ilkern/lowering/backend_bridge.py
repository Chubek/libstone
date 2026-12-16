"""ILKERN lowering kernel: frame lowering bridge to bekern."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.codegen.frame_lowering import KERNEL as BEKERN_FRAME_LOWERING
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _lower_frame(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_FRAME_LOWERING.run({"data": data}, operation="lower_frame")
    return {"machine_ir": result["result"]}


def _assign_stack_slots(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_FRAME_LOWERING.run({"data": data}, operation="assign_stack_slots")
    return {"machine_ir": result["result"]}


def _compute_frame_size(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_FRAME_LOWERING.run({"data": data}, operation="compute_frame_size")
    return {"frame": result["result"]}


def _describe_frame(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"frame": as_mapping(data), "backend": BEKERN_FRAME_LOWERING.advertisement}


KERNEL = make_kernel(
    "ilkern.lowering.backend_bridge",
    category="lowering",
    stage="backend",
    operations=("lower_frame", "assign_stack_slots", "compute_frame_size", "describe_frame"),
    input_types=("lir_function", "machine_ir"),
    output_types=("machine_ir", "frame_layout"),
    description="Lower ILKERN LIR frames through bekern frame-lowering kernels.",
    metadata={"dependencies": ["domainlet.bekern.codegen.frame_lowering", "domainlet.bekern.codegen.calling_convention"]},
    executor=dispatched(
        {
            "lower_frame": _lower_frame,
            "assign_stack_slots": _assign_stack_slots,
            "compute_frame_size": _compute_frame_size,
            "describe_frame": _describe_frame,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
