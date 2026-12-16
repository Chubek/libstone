"""ILKERN SSA kernel: pruned, memory, gated, and conventional SSA."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.ir.mem2reg import KERNEL as LANGSYS_MEM2REG
from domainlet.langsys.ir.ssa_builder import KERNEL as LANGSYS_SSA


def _definitions_and_uses(module: Mapping[str, Any]) -> tuple[dict[str, set[str]], dict[str, set[str]]]:
    definitions: dict[str, set[str]] = {}
    uses: dict[str, set[str]] = {}
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            block_name = str(block.get("name", "entry"))
            definitions.setdefault(block_name, set())
            uses.setdefault(block_name, set())
            for raw_instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(raw_instruction)
                if instruction.get("result"):
                    definitions[block_name].add(str(instruction["result"]))
                for operand in as_list(instruction.get("operands", instruction.get("args", []))):
                    if isinstance(operand, str) and operand.startswith("%"):
                        uses[block_name].add(operand)
    return definitions, uses


def _build_pruned_ssa(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    definitions, uses = _definitions_and_uses(module)
    phi_blocks = []
    all_defs: dict[str, set[str]] = {}
    for block, names in definitions.items():
        for name in names:
            all_defs.setdefault(name, set()).add(block)
    for name, blocks in sorted(all_defs.items()):
        use_blocks = {block for block, block_uses in uses.items() if name in block_uses}
        if len(blocks) > 1 and use_blocks:
            phi_blocks.append({"value": name, "blocks": sorted(blocks | use_blocks), "pruned": True})
    langsys = LANGSYS_SSA.run({"data": module}, operation="build_ssa")["result"]
    return {"module": {**module, "ssa_form": "pruned", "phis": phi_blocks}, "langsys_ssa": langsys}


def _build_memory_ssa(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    memory_version = 0
    accesses = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            for raw_instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(raw_instruction)
                opcode = str(instruction.get("op", instruction.get("opcode", "")))
                if opcode in {"load", "store", "call", "alloca"}:
                    memory_version += 1
                    accesses.append(
                        {
                            "version": f"mem{memory_version}",
                            "op": opcode,
                            "block": block.get("name", "entry"),
                            "result": instruction.get("result", ""),
                        }
                    )
    mem2reg = LANGSYS_MEM2REG.run({"data": module}, operation="promote_memory")["result"]
    return {"module": {**module, "ssa_form": "memory", "memory_ssa": accesses}, "langsys_mem2reg": mem2reg}


def _build_gated_ssa(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    gates = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            condition = block.get("condition", block.get("guard"))
            if condition is not None:
                gates.append({"block": block.get("name", "entry"), "condition": condition, "successors": as_list(block.get("successors", []))})
    return {"module": {**module, "ssa_form": "gated", "gates": gates}}


def _build_cssa(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    copies = []
    for raw_phi in as_list(module.get("phis", [])):
        phi = as_mapping(raw_phi)
        target = str(phi.get("result", phi.get("value", "")))
        for index, incoming in enumerate(as_list(phi.get("incoming", []))):
            copies.append({"from": incoming, "to": f"{target}.cssa{index}", "phi": target})
    return {"module": {**module, "ssa_form": "cssa", "parallel_copies": copies}}


KERNEL = make_kernel(
    "ilkern.ssa.advanced_ssa",
    category="ssa",
    stage="middle",
    operations=("build_pruned_ssa", "build_memory_ssa", "build_gated_ssa", "build_cssa"),
    input_types=("il_module", "cfg"),
    output_types=("ssa_module", "memory_ssa", "gated_ssa", "cssa"),
    description="Build advanced SSA variants over ILKERN JSON modules.",
    metadata={
        "dependencies": [
            "domainlet.langsys.ir.ssa_builder",
            "domainlet.langsys.ir.mem2reg",
        ]
    },
    executor=dispatched(
        {
            "build_pruned_ssa": _build_pruned_ssa,
            "build_memory_ssa": _build_memory_ssa,
            "build_gated_ssa": _build_gated_ssa,
            "build_cssa": _build_cssa,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
