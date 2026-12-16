"""ILKERN lowering kernel: build high-level IR functions."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_function
from domainlet.ilkern._kernelkit import make_kernel


def _lower_ast(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    function.setdefault("level", "HIL")
    return {"function": function}


def _build_hir_function(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    function["name"] = payload.get("name", function.get("name", "anonymous"))
    function["signature"] = payload.get("signature", {})
    return {"function": function}


def _hoist_expr(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    function.setdefault("hoisted", [])
    return {"function": function}


def _canonicalize_names(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = ensure_function(data)
    for block in as_list(function.get("blocks", [])):
        block = as_mapping(block)
        for instruction in as_list(block.get("instructions", [])):
            instruction = as_mapping(instruction)
            result = instruction.get("result")
            if isinstance(result, str) and result and not result.startswith("%"):
                instruction["result"] = f"%{result}"
    return {"function": function}


KERNEL = make_kernel(
    "ilkern.lowering.hir_builder",
    category="lowering",
    stage="hil",
    operations=("lower_ast", "build_hir_function", "hoist_expr", "canonicalize_names"),
    input_types=("ast", "function_spec"),
    output_types=("hil_function",),
    description="Project imported ASTs into high-level function-shaped ILKERN.",
    metadata={"dependencies": ["domainlet.fekern.ast.normalization", "domainlet.langsys.ir.cfg_builder", "domainlet.bekern.layout.block_placement"]},
    executor=dispatched(
        {
            "lower_ast": _lower_ast,
            "build_hir_function": _build_hir_function,
            "hoist_expr": _hoist_expr,
            "canonicalize_names": _canonicalize_names,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
