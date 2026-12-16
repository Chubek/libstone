"""ILKERN core kernel: basic-block container."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _make_block(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    block = as_mapping(data)
    block.setdefault("name", block.get("name", payload.get("name", "entry")))
    block.setdefault("instructions", as_list(block.get("instructions", payload.get("instructions", []))))
    block.setdefault("predecessors", [])
    block.setdefault("successors", [])
    return {"block": block}


def _append_instruction(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    block = as_mapping(data)
    instruction = payload.get("instruction")
    if instruction is not None:
        block.setdefault("instructions", []).append(instruction)
    return {"block": block}


def _set_terminator(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    block = as_mapping(data)
    block["terminator"] = payload.get("terminator", {"op": "br", "operands": []})
    return {"block": block}


def _link_successors(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    block = as_mapping(data)
    successors = as_list(payload.get("successors", block.get("successors", [])))
    block["successors"] = successors
    block["terminator"] = block.get("terminator", {"op": "br", "operands": successors})
    return {"block": block}


def _list_phis(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    block = as_mapping(data)
    phis = [
        instruction
        for instruction in as_list(block.get("instructions", []))
        if as_mapping(instruction).get("op") == "phi"
    ]
    return {"phis": phis, "count": len(phis)}


KERNEL = make_kernel(
    "ilkern.core.il_block",
    category="core",
    stage="representation",
    operations=("make_block", "append_instruction", "set_terminator", "link_successors", "list_phis"),
    input_types=("block_spec", "instruction", "successors"),
    output_types=("il_block", "phi_list"),
    description="Create and connect basic blocks, leaving phi placement to higher kernels.",
    metadata={"dependencies": ["domainlet.fekern.ast.source_map", "domainlet.langsys.ir.cfg_builder", "domainlet.bekern.layout.block_placement"]},
    executor=dispatched(
        {
            "make_block": _make_block,
            "append_instruction": _append_instruction,
            "set_terminator": _set_terminator,
            "link_successors": _link_successors,
            "list_phis": _list_phis,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
