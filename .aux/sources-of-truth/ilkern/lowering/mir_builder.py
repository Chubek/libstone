"""ILKERN lowering kernel: lower HIL to middle-level IR."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_function
from domainlet.ilkern._kernelkit import make_kernel


def _lower_hir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    function["level"] = "MIR"
    return {"function": function}


def _materialize_temporaries(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    temporaries: list[str] = []
    for block in as_list(function.get("blocks", [])):
        block = as_mapping(block)
        for instruction in as_list(block.get("instructions", [])):
            instruction = as_mapping(instruction)
            if not instruction.get("result"):
                temporary = f"%t{len(temporaries)}"
                instruction["result"] = temporary
                temporaries.append(temporary)
    function["temporaries"] = temporaries
    return {"function": function}


def _lower_control(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    function["control_lowered"] = True
    return {"function": function}


def _build_mir_module(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    return {"module": {"functions": [function], "level": "MIR"}}


KERNEL = make_kernel(
    "ilkern.lowering.mir_builder",
    category="lowering",
    stage="mir",
    operations=("lower_hir", "materialize_temporaries", "lower_control", "build_mir_module"),
    input_types=("hil_function", "hir_module"),
    output_types=("mir_function", "mir_module"),
    description="Lower HIL-shaped ILKERN into explicit temporary and control-flow MIR.",
    metadata={"dependencies": ["domainlet.langsys.ir.cfg_builder", "domainlet.langsys.ir.mem2reg", "domainlet.bekern.isel.legalization"]},
    executor=dispatched(
        {
            "lower_hir": _lower_hir,
            "materialize_temporaries": _materialize_temporaries,
            "lower_control": _lower_control,
            "build_mir_module": _build_mir_module,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
