"""ILKERN opt kernel: dead code, dead stores, reachability, and copy propagation."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    block_instructions,
    dispatched,
    ensure_block,
    ensure_function,
    ensure_module,
    walk_instructions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.fekern.semantic.effect_analysis import KERNEL as FEKERN_EFFECTS
from domainlet.langsys.analyzer.side_effect import KERNEL as LANGSYS_SIDE_EFFECT
from domainlet.langsys.optimization.copy_propagation import KERNEL as LANGSYS_COPY_PROP
from domainlet.langsys.optimization.dead_code_elimination import KERNEL as LANGSYS_DCE
from domainlet.langsys.optimization.dead_store_elimination import KERNEL as LANGSYS_DSE
from domainlet.langsys.transformer.licm import ConservativePolicy

_POLICY = ConservativePolicy()
_SIDE_EFFECT_OPS = _POLICY.SIDE_EFFECT_OPS
_SAFE_OPS = _POLICY.SAFE_OPS
_TERMINATOR_OPS = {"branch", "cond_br", "br", "jnz", "jump", "ret", "return", "switch"}


def _op_of(instruction: Mapping[str, Any]) -> str:
    return str(instruction.get("op", instruction.get("opcode", "nop")))


def _operand_names(instruction: Mapping[str, Any]) -> list[str]:
    operands = instruction.get("operands", instruction.get("args", []))
    return [str(item) for item in as_list(operands)]


def _classify_effects(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    classification: dict[str, Any] = {}
    for instruction in walk_instructions(data):
        op = _op_of(instruction)
        if op in _TERMINATOR_OPS:
            category = "terminator"
        elif op in _SIDE_EFFECT_OPS or op.startswith("store_"):
            category = "side_effect"
        elif op in _SAFE_OPS:
            category = "pure"
        else:
            category = "unknown"
        classification.setdefault(category, {}).setdefault(op, 0)
        classification[category][op] += 1
    langsys_result = LANGSYS_SIDE_EFFECT.run(
        {"data": data}, operation="classify_effects"
    )["result"]
    fekern_result = FEKERN_EFFECTS.run({"data": data}, operation="track_effects")["result"]
    return {
        "classification": classification,
        "pure_opcodes": sorted(classification.get("pure", {})),
        "langsys": langsys_result,
        "fekern": fekern_result,
    }


def _used_results(data: Any) -> set[str]:
    used: set[str] = set()
    for function in as_list(ensure_module(data).get("functions", [])):
        for raw_param in as_list(as_mapping(function).get("params", [])):
            used.add(str(raw_param))
    for instruction in walk_instructions(data):
        used.update(_operand_names(instruction))
        for key in ("callee", "condition", "ptr", "address"):
            value = instruction.get(key)
            if isinstance(value, str):
                used.add(value)
    return used


def _eliminate_dead_code(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    used = _used_results(module)
    functions: list[dict[str, Any]] = []
    removed = 0
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                op = _op_of(instruction)
                result = instruction.get("result")
                side_effect = op in _SIDE_EFFECT_OPS or op.startswith("store_") or op in _TERMINATOR_OPS
                if result and str(result) not in used and not side_effect:
                    removed += 1
                    continue
                instructions.append(dict(instruction))
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    langsys_result = LANGSYS_DCE.run({"data": module}, operation="eliminate_dead_code")["result"]
    return {
        "module": {**module, "functions": functions},
        "removed": removed,
        "langsys": langsys_result,
    }


def _remove_dead_stores(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    removed = 0
    dead_slot_report: dict[str, list[str]] = {}
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        function_name = str(function.get("name", "anonymous"))
        allocations: set[str] = {
            str(instruction.get("result"))
            for instruction in walk_instructions({"functions": [function]})
            if _op_of(instruction) in {"alloca", "alloc"} and instruction.get("result")
        }
        address_taken: set[str] = set()
        loaded: set[str] = set()
        for instruction in walk_instructions({"functions": [function]}):
            op = _op_of(instruction)
            operands = _operand_names(instruction)
            if op == "load" and operands:
                loaded.add(operands[0])
            if op == "store" and operands:
                if operands[0] in allocations and operands[1] in allocations:
                    address_taken.add(operands[1])
            if op not in {"load", "store"} and any(operand in allocations for operand in operands):
                address_taken.update(operand for operand in operands if operand in allocations)
        dead_slots = {name for name in allocations if name not in loaded and name not in address_taken}
        dead_slot_report[function_name] = sorted(dead_slots)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                operands = _operand_names(instruction)
                if _op_of(instruction) == "store" and operands and operands[0] in dead_slots:
                    removed += 1
                    continue
                instructions.append(dict(instruction))
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    langsys_result = LANGSYS_DSE.run({"data": module}, operation="remove_dead_stores")["result"]
    return {
        "module": {**module, "functions": functions},
        "removed_stores": removed,
        "dead_slots": dead_slot_report,
        "langsys": langsys_result,
    }


def _prune_unreachable(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    dead_blocks: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        entry = str(function.get("entry", "entry"))
        blocks = [ensure_block(item) for item in as_list(function.get("blocks", []))]
        labels = {str(block.get("name", "entry")) for block in blocks}
        entry = entry if entry in labels else (str(blocks[0].get("name", "entry")) if blocks else entry)
        reachable: set[str] = set()
        stack = [entry]
        while stack:
            current = stack.pop()
            if current in reachable:
                continue
            reachable.add(current)
            for successor in as_list(
                next(block for block in blocks if str(block.get("name", "entry")) == current).get("successors", [])
            ):
                successor = str(successor)
                if successor in labels and successor not in reachable:
                    stack.append(successor)
        kept = [block for block in blocks if str(block.get("name", "entry")) in reachable]
        dead = [str(block.get("name", "entry")) for block in blocks if str(block.get("name", "entry")) not in reachable]
        if dead:
            dead_blocks.append(
                {"function": str(function.get("name", "anonymous")), "blocks": dead}
            )
        functions.append({**function, "blocks": [dict(block) for block in kept]})
    return {
        "module": {**module, "functions": functions},
        "dead_blocks": dead_blocks,
        "pruned": sum(len(entry["blocks"]) for entry in dead_blocks),
    }


def _propagate_copies(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    collapsed = 0
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        copies: dict[str, str] = {}
        for instruction in walk_instructions({"functions": [function]}):
            if _op_of(instruction) in {"copy", "mov"}:
                operands = _operand_names(instruction)
                result = str(instruction.get("result", ""))
                if len(operands) == 1 and result:
                    source = copies.get(operands[0], operands[0])
                    copies[result] = source
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                updated = dict(instruction)
                operands = [
                    copies.get(item, item) for item in _operand_names(instruction)
                ]
                if operands != _operand_names(instruction):
                    collapsed += 1
                    updated["operands"] = operands
                if _op_of(updated) in {"copy", "mov"}:
                    operands = _operand_names(updated)
                    result = str(updated.get("result", ""))
                    if len(operands) == 1 and result and copies.get(result) == operands[0]:
                        continue
                instructions.append(updated)
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    langsys_result = LANGSYS_COPY_PROP.run({"data": module}, operation="propagate_copies")["result"]
    return {
        "module": {**module, "functions": functions},
        "collapsed": collapsed,
        "copy_table": dict(sorted(copies.items())),
        "langsys": langsys_result,
    }


KERNEL = make_kernel(
    "ilkern.opt.dead_code",
    category="opt",
    stage="middle",
    operations=(
        "classify_effects",
        "eliminate_dead_code",
        "remove_dead_stores",
        "prune_unreachable",
        "propagate_copies",
    ),
    input_types=("il_module", "cfg", "alias_info"),
    output_types=("il_module", "effect_classification", "dead_code_report"),
    description="Classify effects, eliminate dead code and stores, prune unreachable blocks, and collapse copies.",
    metadata={
        "dependencies": [
            "domainlet.langsys.optimization.dead_code_elimination",
            "domainlet.langsys.optimization.dead_store_elimination",
            "domainlet.langsys.optimization.copy_propagation",
            "domainlet.langsys.analyzer.side_effect",
            "domainlet.langsys.transformer.licm",
            "domainlet.fekern.semantic.effect_analysis",
        ]
    },
    executor=dispatched(
        {
            "classify_effects": _classify_effects,
            "eliminate_dead_code": _eliminate_dead_code,
            "remove_dead_stores": _remove_dead_stores,
            "prune_unreachable": _prune_unreachable,
            "propagate_copies": _propagate_copies,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
