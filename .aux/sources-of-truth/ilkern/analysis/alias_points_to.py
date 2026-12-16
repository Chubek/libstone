"""ILKERN analysis kernel: alias and points-to facts backed by langsys."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    dispatched,
    ensure_block,
    ensure_instruction,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.analyzer.alias import (
    AliasAnalysisPass,
    BasicBlock as AliasBlock,
    ConstraintGen,
    FunctionIR as AliasFunction,
)
from domainlet.langsys.analyzer.points_to import KERNEL as LANGSYS_POINTS_TO

_CALL_OPS = {"call", "invoke", "syscall"}
_LOAD_OPS = {"load", "load_ptr", "deref"}
_STORE_OPS = {"store", "store_ptr"}
_COPY_OPS = {"copy", "mov", "gep", "ptrtoint", "inttoptr", "bitcast"}


def _operand_names(instruction: Mapping[str, Any]) -> list[str]:
    operands = instruction.get("operands", instruction.get("args", []))
    return [str(item) for item in as_list(operands)]


def _three_address(instruction: Mapping[str, Any]) -> dict[str, Any]:
    op = str(instruction.get("op", instruction.get("opcode", "nop")))
    operands = _operand_names(instruction)
    record: dict[str, Any] = {"op": op}
    result = instruction.get("result")
    if result:
        record["dest"] = str(result)
    if op in _CALL_OPS:
        explicit = instruction.get("callee", instruction.get("fn"))
        if explicit is not None:
            record["callee"] = str(explicit)
            record["args"] = operands
        elif operands and not operands[0].startswith("%"):
            record["callee"] = operands[0]
            record["args"] = operands[1:]
        else:
            record["callee"] = "unknown"
            record["args"] = operands
    elif op in _LOAD_OPS:
        if operands:
            record["ptr"] = operands[0]
    elif op in _STORE_OPS:
        if len(operands) >= 2:
            record["ptr"] = operands[0]
            record["val"] = operands[1]
        elif operands:
            record["ptr"] = operands[0]
    elif op == "phi":
        record["phi_srcs"] = {}
        for position, raw in enumerate(as_list(instruction.get("incoming", []))):
            incoming = as_mapping(raw)
            block = str(incoming.get("block", incoming.get("from", f"pred{position}")))
            value = incoming.get("value", incoming.get("arg", ""))
            record["phi_srcs"][block] = str(value)
    else:
        if len(operands) >= 1:
            record["src1"] = operands[0]
        if len(operands) >= 2:
            record["src2"] = operands[1]
        if op in _COPY_OPS and operands:
            record["src"] = operands[0]
    if "global_name" in instruction:
        record["global_name"] = str(instruction["global_name"])
    return record


def _known_globals(data: Any) -> list[str]:
    names: list[str] = []
    for raw in as_list(as_mapping(data).get("globals", [])):
        item = as_mapping(raw) if isinstance(raw, Mapping) else None
        names.append(str(item.get("name", "")) if item else str(raw))
    return [name for name in names if name]


def _alias_functions(data: Any) -> list[AliasFunction]:
    functions: list[AliasFunction] = []
    for raw_function in module_functions(data):
        name = str(raw_function.get("name", "anonymous"))
        params = [str(item) for item in as_list(raw_function.get("params", []))]
        entry = str(raw_function.get("entry", "entry"))
        blocks: dict[str, AliasBlock] = {}
        for raw_block in as_list(raw_function.get("blocks", [])):
            block = ensure_block(raw_block)
            label = str(block.get("name", f"bb{len(blocks)}"))
            instructions = [
                _three_address(ensure_instruction(item))
                for item in as_list(block.get("instructions", []))
            ]
            blocks[label] = AliasBlock(
                label=label,
                instructions=instructions,
                terminator=None,
                predecessors=[],
                successors=[str(item) for item in as_list(block.get("successors", []))],
            )
        functions.append(
            AliasFunction(name=name, params=params, blocks=blocks, entry=entry)
        )
    return functions


def _solve(data: Any) -> Any:
    return AliasAnalysisPass(known_globals=_known_globals(data)).run(
        _alias_functions(data)
    )


def _resolve_variable(result: Any, name: str) -> str:
    if name in result.pts:
        return name
    matches = [var for var in result.pts if var.endswith(f"::{name}")]
    return matches[0] if len(matches) == 1 else name


def _locations(locations: Any) -> list[str]:
    return sorted(repr(loc) for loc in locations)


def _solve_points_to(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = _solve(data)
    report = result.report
    langsys_result = LANGSYS_POINTS_TO.run({"data": data}, operation="andersen_analysis")["result"]
    return {
        "points_to": {var: _locations(locs) for var, locs in result.pts.items()},
        "report": {
            "total_variables": report.total_variables,
            "total_constraints": report.total_constraints,
            "iterations": report.iterations,
            "worklist_pops": report.worklist_pops,
            "edges_added": report.edges_added,
        },
        "langsys": langsys_result,
    }


def _query_alias(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    left = str(payload.get("left", payload.get("a", "")))
    right = str(payload.get("right", payload.get("b", "")))
    if not left or not right:
        raise ValueError("query_alias requires 'left' and 'right' variable names")
    result = _solve(data)
    left_var = _resolve_variable(result, left)
    right_var = _resolve_variable(result, right)
    return {
        "left": left,
        "right": right,
        "qualified_left": left_var,
        "qualified_right": right_var,
        "may_alias": result.may_alias(left_var, right_var),
        "must_alias": result.must_alias(left_var, right_var),
        "left_points_to": _locations(result.points_to(left_var)),
        "right_points_to": _locations(result.points_to(right_var)),
    }


def _mod_ref(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = _solve(data)
    function = str(payload.get("function", ""))
    if function:
        return {"function": function, "mod_set": _locations(result.mod_set(function))}
    summaries = {}
    for raw_function in module_functions(data):
        name = str(raw_function.get("name", "anonymous"))
        summaries[name] = _locations(result.mod_set(name))
    return {"mod_sets": summaries}


def _build_constraint_graph(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    constraints, variables = ConstraintGen.generate(
        _alias_functions(data), known_globals=_known_globals(data)
    )
    return {
        "constraints": [repr(constraint) for constraint in constraints],
        "variables": sorted(variables),
        "total": len(constraints),
    }


KERNEL = make_kernel(
    "ilkern.analysis.alias_points_to",
    category="analysis",
    stage="middle",
    operations=("solve_points_to", "query_alias", "mod_ref", "build_constraint_graph"),
    input_types=("il_module", "cfg"),
    output_types=("points_to_table", "alias_answer", "constraint_graph"),
    description="Solve Andersen points-to and alias queries over ILKERN modules via langsys.",
    metadata={
        "dependencies": [
            "domainlet.langsys.analyzer.alias",
            "domainlet.langsys.analyzer.points_to",
        ]
    },
    executor=dispatched(
        {
            "solve_points_to": _solve_points_to,
            "query_alias": _query_alias,
            "mod_ref": _mod_ref,
            "build_constraint_graph": _build_constraint_graph,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
