"""ILKERN lowering kernel: bridge to backend calling conventions."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.codegen.calling_convention import KERNEL as BEKERN_CALLING_CONVENTION
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _assign_args(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_CALLING_CONVENTION.run({"data": data}, operation="assign_args")
    return {"lowered_call": result["result"], "abi": BEKERN_CALLING_CONVENTION.advertisement}


def _lower_call(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_CALLING_CONVENTION.run({"data": data}, operation="lower_call")
    return {"lowered_call": result["result"]}


def _lower_return(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_CALLING_CONVENTION.run({"data": data}, operation="lower_return")
    return {"lowered_return": result["result"]}


def _describe_abi(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"abi": BEKERN_CALLING_CONVENTION.advertisement, "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.lowering.call_abi_builder",
    category="lowering",
    stage="backend",
    operations=("assign_args", "lower_call", "lower_return", "describe_abi"),
    input_types=("mir_call", "abi_descriptor"),
    output_types=("lowered_call", "abi_descriptor"),
    description="Lower ILKERN calls through bekern calling-convention kernels.",
    metadata={"dependencies": ["domainlet.bekern.codegen.calling_convention"]},
    executor=dispatched(
        {
            "assign_args": _assign_args,
            "lower_call": _lower_call,
            "lower_return": _lower_return,
            "describe_abi": _describe_abi,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
