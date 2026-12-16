"""ILKERN lowering kernel: explicit phi placement and pruning."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


def _insert_phi_nodes(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    variable = payload.get("variable", "%v")
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            if len(as_list(block.get("predecessors", []))) > 1:
                block.setdefault("instructions", []).insert(
                    0, {"op": "phi", "result": variable, "operands": as_list(block.get("predecessors", []))}
                )
    return {"module": module}


def _prune_phis(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    count = 0
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            kept: list[Any] = []
            for instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(instruction)
                if instruction.get("op") == "phi" and not instruction.get("operands"):
                    count += 1
                else:
                    kept.append(instruction)
            block["instructions"] = kept
    return {"module": module, "pruned": count}


def _canonicalize_phis(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            for instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(instruction)
                if instruction.get("op") == "phi":
                    instruction["operands"] = as_list(instruction.get("operands", []))
    return {"module": module}


def _lower_phi_to_copies(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    lowered = 0
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            block["instructions"] = [
                as_mapping(instruction)
                for instruction in as_list(block.get("instructions", []))
                if as_mapping(instruction).get("op") != "phi"
            ]
            lowered += 1
    return {"module": module, "lowered_blocks": lowered}


KERNEL = make_kernel(
    "ilkern.lowering.phi_builder",
    category="lowering",
    stage="ssa",
    operations=("insert_phi_nodes", "prune_phis", "canonicalize_phis", "lower_phi_to_copies"),
    input_types=("ssa_module", "join_blocks"),
    output_types=("ssa_module", "phi_report"),
    description="Manage phi nodes independently so SSA permutations remain composable.",
    metadata={"dependencies": ["domainlet.langsys.ir.ssa_builder", "domainlet.langsys.ir.phi_elimination", "domainlet.fekern.ast.source_map"]},
    executor=dispatched(
        {
            "insert_phi_nodes": _insert_phi_nodes,
            "prune_phis": _prune_phis,
            "canonicalize_phis": _canonicalize_phis,
            "lower_phi_to_copies": _lower_phi_to_copies,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
