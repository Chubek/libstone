"""ILKERN analysis kernel: escape tracking and nullability over IL values."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    block_instructions,
    dispatched,
    module_functions,
    walk_instructions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.analyzer.escape_analysis import KERNEL as LANGSYS_ESCAPE
from domainlet.langsys.analyzer.nullability import KERNEL as LANGSYS_NULLABILITY
from domainlet.langsys.memory.escape_tracking import KERNEL as LANGSYS_ESCAPE_TRACKING

_ALLOC_OPS = {"alloca", "malloc", "calloc", "realloc", "new", "alloc"}
_ESCAPING_OPS = {"call", "invoke", "syscall", "store", "return", "ret"}
_NULL_LITERALS = {"null", "nullptr", "none", "nil"}
_NULL_CHECK_OPS = {"is_null", "not_null", "check_null", "null_check"}


def _operand_names(instruction: Mapping[str, Any]) -> list[str]:
    operands = instruction.get("operands", instruction.get("args", []))
    return [str(item) for item in as_list(operands)]


def _op_of(instruction: Mapping[str, Any]) -> str:
    return str(instruction.get("op", instruction.get("opcode", "nop")))


def _escape_table(data: Any) -> dict[str, dict[str, Any]]:
    table: dict[str, dict[str, Any]] = {}
    for function in module_functions(data):
        function_name = str(function.get("name", "anonymous"))
        allocations = {
            str(instruction.get("result")): instruction
            for instruction in walk_instructions({"functions": [function]})
            if _op_of(instruction) in _ALLOC_OPS and instruction.get("result")
        }
        uses: dict[str, list[dict[str, Any]]] = {name: [] for name in allocations}
        for instruction in walk_instructions({"functions": [function]}):
            op = _op_of(instruction)
            for position, operand in enumerate(_operand_names(instruction)):
                if operand not in allocations:
                    continue
                escaping = op in _ESCAPING_OPS
                if op == "store" and position == 0:
                    escaping = False
                uses[operand].append(
                    {"op": op, "position": position, "escaping": escaping}
                )
        for name, records in uses.items():
            escaped = any(record["escaping"] for record in records)
            table[f"{function_name}::{name}"] = {
                "op": _op_of(allocations[name]),
                "escapes": escaped,
                "use_count": len(records),
                "escaping_uses": sum(1 for record in records if record["escaping"]),
            }
    return table


def _track_escape(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    table = _escape_table(data)
    langsys_result = LANGSYS_ESCAPE.run({"data": data}, operation="track_capture")["result"]
    return {
        "escape_table": table,
        "escaping": sorted(name for name, info in table.items() if info["escapes"]),
        "langsys": langsys_result,
    }


def _decide_stack_allocation(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    table = _escape_table(data)
    decisions = {
        name: "stack" if not info["escapes"] else "heap"
        for name, info in table.items()
    }
    tracking = LANGSYS_ESCAPE_TRACKING.run(
        {"data": {"allocations": sorted(table)}}, operation="classify_allocation"
    )["result"]
    return {"decisions": decisions, "langsys": tracking}


def _nullable_table(data: Any) -> tuple[dict[str, Any], set[str]]:
    nullable: dict[str, list[str]] = {}
    checks: set[str] = set()
    for function in module_functions(data):
        for instruction in walk_instructions({"functions": [function]}):
            op = _op_of(instruction)
            operands = _operand_names(instruction)
            result = str(instruction.get("result", ""))
            if op == "const" and str(instruction.get("value", "")) in _NULL_LITERALS:
                nullable.setdefault(result, []).append("null-literal")
            for operand in operands:
                if operand in nullable:
                    nullable.setdefault(result, []).append(f"from:{operand}")
            if op in _NULL_CHECK_OPS or (
                op in {"branch", "cond_br", "jnz"}
                and any(operand in nullable for operand in operands)
            ):
                for operand in operands:
                    checks.add(operand)
    return nullable, checks


def _track_nullability(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    nullable, checks = _nullable_table(data)
    langsys_result = LANGSYS_NULLABILITY.run(
        {"data": {"nullable": sorted(nullable)}}, operation="validate_input"
    )["result"]
    return {
        "nullable_values": {name: sorted(set(reasons)) for name, reasons in nullable.items()},
        "checked_values": sorted(checks),
        "unchecked": sorted(set(nullable) - checks),
        "langsys": langsys_result,
    }


def _report_nullable_paths(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    nullable, checks = _nullable_table(data)
    paths: list[dict[str, Any]] = []
    for function in module_functions(data):
        function_name = str(function.get("name", "anonymous"))
        for block in as_list(function.get("blocks", [])):
            block_name = str(as_mapping(block).get("name", "entry"))
            for instruction in block_instructions(block):
                operands = _operand_names(instruction)
                risky = [
                    operand
                    for operand in operands
                    if operand in nullable and operand not in checks
                ]
                if risky:
                    paths.append(
                        {
                            "function": function_name,
                            "block": block_name,
                            "op": _op_of(instruction),
                            "nullable_operands": risky,
                        }
                    )
    return {"risky_paths": paths, "total": len(paths)}


KERNEL = make_kernel(
    "ilkern.analysis.escape_nullability",
    category="analysis",
    stage="middle",
    operations=(
        "track_escape",
        "decide_stack_allocation",
        "track_nullability",
        "report_nullable_paths",
    ),
    input_types=("il_module", "ir_function"),
    output_types=("escape_table", "nullability_report", "allocation_decisions"),
    description="Track value escape, stack-allocation decisions, and nullable flows over ILKERN modules.",
    metadata={
        "dependencies": [
            "domainlet.langsys.analyzer.escape_analysis",
            "domainlet.langsys.analyzer.nullability",
            "domainlet.langsys.memory.escape_tracking",
        ]
    },
    executor=dispatched(
        {
            "track_escape": _track_escape,
            "decide_stack_allocation": _decide_stack_allocation,
            "track_nullability": _track_nullability,
            "report_nullable_paths": _report_nullable_paths,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
