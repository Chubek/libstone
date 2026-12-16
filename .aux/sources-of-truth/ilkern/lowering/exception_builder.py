"""ILKERN lowering kernel: exception and landing-pad lowering."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.langsys.generator.exception_table import KERNEL as LANGSYS_EXCEPTION_TABLE
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _emit_landing_pads(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": as_mapping(data), "landing_pads": []}


def _lower_throw(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": as_mapping(data), "lowered_throw": True}


def _build_exception_table(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = LANGSYS_EXCEPTION_TABLE.run({"data": data}, operation="emit_lsda")
    return {"table": result["result"]}


def _describe_unwind(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"unwind": True, "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.lowering.exception_builder",
    category="lowering",
    stage="backend",
    operations=("emit_landing_pads", "lower_throw", "build_exception_table", "describe_unwind"),
    input_types=("hir_function", "exception_ir"),
    output_types=("exception_table", "lir_function"),
    description="Build exception tables and landing pads for ILKERN call graphs.",
    metadata={"dependencies": ["domainlet.langsys.generator.exception_table", "domainlet.langsys.generator.stack_maps"]},
    executor=dispatched(
        {
            "emit_landing_pads": _emit_landing_pads,
            "lower_throw": _lower_throw,
            "build_exception_table": _build_exception_table,
            "describe_unwind": _describe_unwind,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
