"""ILKERN lowering kernel: lower MIR to low-level IR."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_function
from domainlet.ilkern._kernelkit import make_kernel


def _lower_mir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    function["level"] = "LIR"
    return {"function": function}


def _emit_lir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    function.setdefault("lir", [])
    return {"function": function}


def _linearize_blocks(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    blocks = as_list(function.get("blocks", []))
    function["linear_order"] = [as_mapping(block).get("name") for block in blocks]
    return {"function": function}


def _name_registers(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    counter = 0
    for block in as_list(function.get("blocks", [])):
        block = as_mapping(block)
        for instruction in as_list(block.get("instructions", [])):
            instruction = as_mapping(instruction)
            if instruction.get("result") in (None, ""):
                instruction["result"] = f"%r{counter}"
                counter += 1
    function["register_names"] = counter
    return {"function": function}


KERNEL = make_kernel(
    "ilkern.lowering.lir_builder",
    category="lowering",
    stage="lir",
    operations=("lower_mir", "emit_lir", "linearize_blocks", "name_registers"),
    input_types=("mir_function", "mir_module"),
    output_types=("lir_function", "lir_module"),
    description="Lower MIR-shaped ILKERN into register-named, linearized LIR.",
    metadata={"dependencies": ["domainlet.langsys.ir.phi_elimination", "domainlet.bekern.regalloc.live_interval", "domainlet.bekern.codegen.frame_lowering"]},
    executor=dispatched(
        {
            "lower_mir": _lower_mir,
            "emit_lir": _emit_lir,
            "linearize_blocks": _linearize_blocks,
            "name_registers": _name_registers,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
