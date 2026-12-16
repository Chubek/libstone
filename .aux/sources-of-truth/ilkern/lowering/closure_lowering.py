"""ILKERN lowering kernel: closure and trampoline lowering."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.langsys.generator.trampoline_gen import KERNEL as LANGSYS_TRAMPOLINE
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _lower_closure(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": as_mapping(data), "closure_lowered": True}


def _emit_trampoline(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = LANGSYS_TRAMPOLINE.run({"data": data}, operation="emit_closure_trampoline")
    return {"trampoline": result["result"]}


def _bind_environment(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": as_mapping(data), "environment_bound": True}


def _describe_closure_layout(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"data": as_mapping(data), "layout": "closure"}


KERNEL = make_kernel(
    "ilkern.lowering.closure_lowering",
    category="lowering",
    stage="middle",
    operations=("lower_closure", "emit_trampoline", "bind_environment", "describe_closure_layout"),
    input_types=("hir_lambda", "closure_ir"),
    output_types=("lir_closure", "trampoline_ir"),
    description="Lower closures into explicit environment bundles and trampolines.",
    metadata={"dependencies": ["domainlet.langsys.generator.trampoline_gen", "domainlet.fekern.semantic.capture_analysis"]},
    executor=dispatched(
        {
            "lower_closure": _lower_closure,
            "emit_trampoline": _emit_trampoline,
            "bind_environment": _bind_environment,
            "describe_closure_layout": _describe_closure_layout,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
