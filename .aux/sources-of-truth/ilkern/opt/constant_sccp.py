"""ILKERN opt kernel: constant folding and sparse conditional propagation."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    block_instructions,
    dispatched,
    ensure_block,
    ensure_function,
    ensure_instruction,
    ensure_module,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.optimization.constant_folding import KERNEL as LANGSYS_FOLD
from domainlet.langsys.optimization.sparse_conditional_constant_propagation import (
    KERNEL as LANGSYS_SCCP,
)

_FOLDABLE_OPS = {
    "add": lambda a, b: a + b,
    "sub": lambda a, b: a - b,
    "mul": lambda a, b: a * b,
    "and": lambda a, b: a & b,
    "or": lambda a, b: a | b,
    "xor": lambda a, b: a ^ b,
    "shl": lambda a, b: a << b,
    "shr": lambda a, b: a >> b,
}
_BRANCH_OPS = {"branch", "cond_br", "br", "jnz"}
_CONST_OPS = {"const", "constant", "literal"}


def _operand_values(instruction: Mapping[str, Any]) -> list[Any]:
    return as_list(instruction.get("operands", instruction.get("args", [])))


def _op_of(instruction: Mapping[str, Any]) -> str:
    return str(instruction.get("op", instruction.get("opcode", "nop")))


def _literal(value: Any) -> int | None:
    if isinstance(value, bool):
        return None
    if isinstance(value, int):
        return value
    return None


def _fold_instruction(instruction: Mapping[str, Any], constants: Mapping[str, int]) -> tuple[dict[str, Any], bool]:
    op = _op_of(instruction)
    fold = _FOLDABLE_OPS.get(op)
    if fold is None:
        return dict(instruction), False
    operands = _operand_values(instruction)
    if len(operands) != 2:
        return dict(instruction), False
    left = _literal(operands[0])
    if left is None:
        left = constants.get(str(operands[0]))
    right = _literal(operands[1])
    if right is None:
        right = constants.get(str(operands[1]))
    if left is None or right is None:
        return dict(instruction), False
    try:
        value = int(fold(int(left), int(right)))
    except (ZeroDivisionError, ValueError):
        return dict(instruction), False
    updated = dict(instruction)
    updated["op"] = "const"
    updated["operands"] = []
    updated["value"] = value
    return updated, True


def _local_constants(function: Mapping[str, Any]) -> dict[str, int]:
    constants: dict[str, int] = {}
    for raw_block in as_list(function.get("blocks", [])):
        block = ensure_block(raw_block)
        for instruction in block_instructions(block):
            if _op_of(instruction) in _CONST_OPS:
                value = _literal(instruction.get("value", instruction.get("literal")))
                result = instruction.get("result")
                if value is not None and result:
                    constants[str(result)] = int(value)
    return constants


def _fold_constants(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    folded = 0
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        constants = _local_constants(function)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                updated, changed = _fold_instruction(instruction, constants)
                if changed:
                    folded += 1
                    result = updated.get("result")
                    if result:
                        constants[str(result)] = int(updated["value"])
                instructions.append(updated)
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    langsys_result = LANGSYS_FOLD.run({"data": module}, operation="fold_constants")["result"]
    return {"module": {**module, "functions": functions}, "folded": folded, "langsys": langsys_result}


def _propagate_constants(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    replaced = 0
    constants_report: dict[str, dict[str, int]] = {}
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        constants = _local_constants(function)
        constants_report[str(function.get("name", "anonymous"))] = dict(sorted(constants.items()))
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                updated = dict(instruction)
                operands = [
                    constants.get(str(item), item) for item in _operand_values(instruction)
                ]
                if operands != _operand_values(instruction):
                    replaced += 1
                    updated["operands"] = operands
                instructions.append(updated)
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    return {
        "module": {**module, "functions": functions},
        "replaced": replaced,
        "constants": constants_report,
    }


def _prune_feasible_edges(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    pruned: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        constants = _local_constants(function)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            successors = [str(item) for item in as_list(block.get("successors", []))]
            condition = block.get("condition")
            if condition is not None and len(successors) == 2:
                value = constants.get(str(condition))
                if value is None:
                    value = _literal(condition)
                if value is not None:
                    keep = successors[0] if int(value) != 0 else successors[1]
                    pruned.append(
                        {
                            "function": str(function.get("name", "anonymous")),
                            "block": str(block.get("name", "entry")),
                            "kept": keep,
                            "dropped": [item for item in successors if item != keep],
                        }
                    )
                    successors = [keep]
            blocks.append({**block, "successors": successors})
        functions.append({**function, "blocks": blocks})
    return {"module": {**module, "functions": functions}, "pruned_edges": pruned}


def _solve_sccp(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    states: dict[str, Any] = {}
    edges: dict[str, list[str]] = {}
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        constants = _local_constants(function)
        for _ in range(16):
            changed = False
            for raw_block in as_list(function.get("blocks", [])):
                block = ensure_block(raw_block)
                for instruction in block_instructions(block):
                    result = instruction.get("result")
                    if not result:
                        continue
                    key = f"{name}::{result}"
                    updated, folded = _fold_instruction(instruction, constants)
                    if folded:
                        constants[str(result)] = int(updated["value"])
                        if states.get(key) != updated["value"]:
                            states[key] = int(updated["value"])
                            changed = True
                    elif key not in states:
                        states[key] = "top"
            feasible = []
            for raw_block in as_list(function.get("blocks", [])):
                block = ensure_block(raw_block)
                successors = [str(item) for item in as_list(block.get("successors", []))]
                condition = block.get("condition")
                if condition is not None and len(successors) == 2:
                    value = constants.get(str(condition), _literal(condition))
                    if value is not None:
                        feasible.append(successors[0] if int(value) != 0 else successors[1])
                        continue
                feasible.extend(successors)
            if edges.get(name) == feasible and not changed:
                break
            edges[name] = feasible
    langsys_result = LANGSYS_SCCP.run({"data": data}, operation="propagate_constants")["result"]
    return {
        "states": dict(sorted(states.items())),
        "feasible_edges": edges,
        "langsys": langsys_result,
    }


KERNEL = make_kernel(
    "ilkern.opt.constant_sccp",
    category="opt",
    stage="middle",
    operations=("fold_constants", "propagate_constants", "prune_feasible_edges", "solve_sccp"),
    input_types=("il_module", "ssa_cfg"),
    output_types=("il_module", "constant_states", "feasible_edges"),
    description="Fold constants, propagate literals, and run sparse conditional propagation over ILKERN modules.",
    metadata={
        "dependencies": [
            "domainlet.langsys.optimization.constant_folding",
            "domainlet.langsys.optimization.sparse_conditional_constant_propagation",
            "domainlet.langsys.optimization.range_analysis",
        ]
    },
    executor=dispatched(
        {
            "fold_constants": _fold_constants,
            "propagate_constants": _propagate_constants,
            "prune_feasible_edges": _prune_feasible_edges,
            "solve_sccp": _solve_sccp,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
