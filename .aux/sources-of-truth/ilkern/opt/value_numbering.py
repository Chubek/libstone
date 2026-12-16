"""ILKERN opt kernel: value numbering, GVN, and common subexpression reuse."""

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
from domainlet.langsys.ir.value_numbering import KERNEL as LANGSYS_VN
from domainlet.langsys.optimization.common_subexpression_elimination import (
    KERNEL as LANGSYS_CSE,
)
from domainlet.langsys.optimization.global_value_numbering import KERNEL as LANGSYS_GVN

_PURE_FOLDABLE = {"add", "sub", "mul", "and", "or", "xor", "shl", "shr", "copy", "mov"}


def _op_of(instruction: Mapping[str, Any]) -> str:
    return str(instruction.get("op", instruction.get("opcode", "nop")))


def _operand_key(instruction: Mapping[str, Any], table: Mapping[str, int]) -> tuple[Any, ...]:
    operands = as_list(instruction.get("operands", instruction.get("args", [])))
    key: list[Any] = []
    for item in operands:
        name = str(item)
        if name in table:
            key.append(f"vn{table[name]}")
        else:
            key.append(name)
    return tuple(key)


def _number_function(function: Mapping[str, Any]) -> tuple[dict[str, int], list[dict[str, Any]], int]:
    table: dict[str, int] = {}
    seen: dict[tuple[Any, ...], int] = {}
    instructions: list[dict[str, Any]] = []
    duplicates = 0
    for raw_block in as_list(function.get("blocks", [])):
        block = ensure_block(raw_block)
        block_instructions_list: list[dict[str, Any]] = []
        for instruction in block_instructions(block):
            op = _op_of(instruction)
            updated = dict(instruction)
            result = str(instruction.get("result", ""))
            literal = instruction.get("value", instruction.get("literal"))
            if op in _PURE_FOLDABLE and result:
                key = (op, _operand_key(instruction, table))
                if literal is not None:
                    key = (op, "literal", literal)
                if key in seen:
                    number = seen[key]
                    duplicates += 1
                    updated = {
                        "op": "copy",
                        "operands": [f"%vn{number}"],
                        "result": result,
                    }
                else:
                    number = len(seen)
                    seen[key] = number
                table[result] = number
            elif result:
                table[result] = len(seen) + len(table)
            block_instructions_list.append(updated)
        instructions.append({**block, "instructions": block_instructions_list})
    return table, instructions, duplicates


def _assign_value_numbers(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    report: dict[str, Any] = {}
    for raw_function in as_list(ensure_module(data).get("functions", [])):
        function = ensure_function(raw_function)
        table, _blocks, _duplicates = _number_function(function)
        report[str(function.get("name", "anonymous"))] = dict(sorted(table.items()))
    langsys_result = LANGSYS_VN.run({"data": data}, operation="assign_values")["result"]
    return {"value_numbers": report, "langsys": langsys_result}


def _fold_equivalences(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    total_duplicates = 0
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        _table, blocks, duplicates = _number_function(function)
        total_duplicates += duplicates
        functions.append({**function, "blocks": blocks})
    gvn_result = LANGSYS_GVN.run({"data": module}, operation="merge_equivalences")["result"]
    return {
        "module": {**module, "functions": functions},
        "redundant": total_duplicates,
        "langsys": gvn_result,
    }


def _find_common_subexpressions(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    report: dict[str, Any] = {}
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        counts: dict[tuple[Any, ...], int] = {}
        for instruction in walk_instructions({"functions": [function]}):
            op = _op_of(instruction)
            if op not in _PURE_FOLDABLE:
                continue
            operands = tuple(str(item) for item in as_list(instruction.get("operands", [])))
            key = (op, operands)
            counts[key] = counts.get(key, 0) + 1
        duplicates = [
            {"expression": list(key), "count": count}
            for key, count in counts.items()
            if count > 1
        ]
        report[str(function.get("name", "anonymous"))] = duplicates
    cse_result = LANGSYS_CSE.run({"data": module}, operation="find_common_subexpressions")["result"]
    return {
        "common_subexpressions": report,
        "total": sum(len(items) for items in report.values()),
        "langsys": cse_result,
    }


def _reuse_values(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    tables: dict[str, Any] = {}
    total_duplicates = 0
    for raw_function in as_list(module.get("functions", [])):
        function = ensure_function(raw_function)
        table, blocks, duplicates = _number_function(function)
        tables[str(function.get("name", "anonymous"))] = dict(sorted(table.items()))
        total_duplicates += duplicates
        functions.append({**function, "blocks": blocks})
    return {
        "module": {**module, "functions": functions},
        "value_table": tables,
        "reused": total_duplicates,
    }


KERNEL = make_kernel(
    "ilkern.opt.value_numbering",
    category="opt",
    stage="middle",
    operations=(
        "assign_value_numbers",
        "fold_equivalences",
        "find_common_subexpressions",
        "reuse_values",
    ),
    input_types=("il_module", "cfg"),
    output_types=("vn_table", "il_module", "cse_report"),
    description="Number values, fold equivalences, and reuse common subexpressions across ILKERN functions.",
    metadata={
        "dependencies": [
            "domainlet.langsys.ir.value_numbering",
            "domainlet.langsys.optimization.global_value_numbering",
            "domainlet.langsys.optimization.common_subexpression_elimination",
        ]
    },
    executor=dispatched(
        {
            "assign_value_numbers": _assign_value_numbers,
            "fold_equivalences": _fold_equivalences,
            "find_common_subexpressions": _find_common_subexpressions,
            "reuse_values": _reuse_values,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
