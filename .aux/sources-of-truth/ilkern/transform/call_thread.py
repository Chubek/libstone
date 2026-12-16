"""ILKERN transform kernel: inlining, jump threading, and cold outlining."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    dispatched,
    ensure_block,
    ensure_instruction,
    ensure_module,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.transformer.inline import (
    BasicBlock as InlineBlock,
    CallGraphBuilder,
    FunctionIR as InlineFunction,
    FunctionInliner,
    SizePolicy,
)
from domainlet.langsys.transformer.jump_threading import KERNEL as LANGSYS_THREADING
from domainlet.langsys.transformer.outlining import KERNEL as LANGSYS_OUTLINING

_CALL_OPS = {"call", "invoke", "syscall"}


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
        record["fn"] = str(
            instruction.get("callee", instruction.get("fn", operands[0] if operands else "unknown"))
        )
        rest = operands[1:] if not (instruction.get("callee") or instruction.get("fn")) else operands
        record["args"] = rest
    elif op in {"load", "deref"}:
        if operands:
            record["ptr"] = operands[0]
    elif op in {"store", "store_ptr"}:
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
            record["phi_srcs"][block] = str(incoming.get("value", incoming.get("arg", "")))
    else:
        if len(operands) >= 1:
            record["src1"] = operands[0]
        if len(operands) >= 2:
            record["src2"] = operands[1]
    return record


def _inline_function(function: Mapping[str, Any]) -> InlineFunction:
    name = str(function.get("name", "anonymous"))
    params = [str(item) for item in as_list(function.get("params", []))]
    entry = str(function.get("entry", "entry"))
    blocks: dict[str, InlineBlock] = {}
    successors_of: dict[str, list[str]] = {}
    for raw_block in as_list(function.get("blocks", [])):
        block = ensure_block(raw_block)
        label = str(block.get("name", f"bb{len(blocks)}"))
        successors = [str(item) for item in as_list(block.get("successors", []))]
        successors_of[label] = successors
        terminator = None
        if len(successors) == 1:
            terminator = {"op": "jump", "target": successors[0]}
        elif len(successors) == 2:
            terminator = {
                "op": "branch",
                "cond": str(block.get("condition", "%cond")),
                "true_target": successors[0],
                "false_target": successors[1],
            }
        blocks[label] = InlineBlock(
            label=label,
            instructions=[
                _three_address(ensure_instruction(item))
                for item in as_list(block.get("instructions", []))
            ],
            terminator=terminator,
            predecessors=[],
            successors=successors,
        )
    for label, successors in successors_of.items():
        for successor in successors:
            if successor in blocks:
                blocks[successor].predecessors.append(label)
    return InlineFunction(
        name=name,
        params=params,
        blocks=blocks,
        entry=entry if entry in blocks else (next(iter(blocks)) if blocks else "entry"),
    )


def _from_three_address(record: Mapping[str, Any]) -> dict[str, Any]:
    op = str(record.get("op", "nop"))
    instruction: dict[str, Any] = {"op": op}
    dest = record.get("dest")
    if dest:
        instruction["result"] = str(dest)
    if op == "call":
        instruction["callee"] = str(record.get("fn", "unknown"))
        instruction["operands"] = [str(item) for item in as_list(record.get("args", []))]
    elif op == "store":
        instruction["operands"] = [
            item for item in (record.get("ptr"), record.get("val")) if item is not None
        ]
    elif op == "phi":
        instruction["incoming"] = [
            {"block": block, "value": value}
            for block, value in as_mapping(record.get("phi_srcs", {})).items()
        ]
    else:
        operands = [
            record.get(key)
            for key in ("src", "ptr", "src1", "src2", "val", "cond")
            if record.get(key) is not None
        ]
        instruction["operands"] = [str(item) for item in operands]
    return instruction


def _serialize_function(function: InlineFunction) -> dict[str, Any]:
    blocks: list[dict[str, Any]] = []
    for label, block in function.blocks.items():
        terminator = block.terminator
        successors = list(block.successors)
        if isinstance(terminator, Mapping) and str(terminator.get("op", "")) == "return":
            successors = []
        blocks.append(
            {
                "name": label,
                "instructions": [_from_three_address(item) for item in block.instructions],
                "successors": successors,
            }
        )
    return {"name": function.name, "params": list(function.params), "blocks": blocks, "entry": function.entry}


def _inline_calls(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions = {
        function.name: function
        for function in (_inline_function(item) for item in module_functions(module))
    }
    max_rounds = int(payload.get("max_rounds", 10))
    max_size = int(payload.get("max_callee_size", 40))
    inliner = FunctionInliner(functions, SizePolicy(max_callee_size=max_size))
    report = inliner.run(max_rounds=max_rounds)
    return {
        "module": {
            **module,
            "functions": [_serialize_function(function) for function in functions.values()],
        },
        "report": {
            "inlined_sites": report.inlined_sites_count,
            "eliminated_calls": report.eliminated_calls_count,
            "rounds": report.rounds_executed,
            "ok": report.ok(),
            "diagnostics": [str(item) for item in report.diagnostics],
        },
    }


def _thread_jumps(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    threaded: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        name = str(function.get("name", "anonymous"))
        blocks = {
            str(ensure_block(item).get("name", "entry")): ensure_block(item)
            for item in as_list(function.get("blocks", []))
        }
        redirections: dict[str, str] = {}
        for label, block in blocks.items():
            successors = [str(item) for item in as_list(block.get("successors", []))]
            if len(successors) != 1:
                continue
            target = successors[0]
            if target not in blocks:
                continue
            target_block = blocks[target]
            target_successors = [str(item) for item in as_list(target_block.get("successors", []))]
            if (
                not as_list(target_block.get("instructions", []))
                and len(target_successors) == 1
                and target_successors[0] != label
            ):
                redirections[label] = target_successors[0]
                threaded.append(
                    {"function": name, "through": label, "to": target_successors[0]}
                )
        def resolve(label: str) -> str:
            seen = {label}
            current = label
            while current in redirections and redirections[current] not in seen:
                current = redirections[current]
                seen.add(current)
            return current

        new_blocks: list[dict[str, Any]] = []
        for label, block in blocks.items():
            if label in redirections:
                continue
            successors = [
                resolve(str(item)) for item in as_list(block.get("successors", []))
            ]
            new_blocks.append({**block, "successors": successors})
        functions.append({**function, "blocks": new_blocks})
    langsys_result = LANGSYS_THREADING.run(
        {"data": {"threaded": threaded}}, operation="validate_input"
    )["result"]
    return {
        "module": {**module, "functions": functions},
        "threaded": threaded,
        "total": len(threaded),
        "langsys": langsys_result,
    }


def _outline_cold_region(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    threshold = float(payload.get("cold_threshold", 0.1))
    functions: list[dict[str, Any]] = []
    candidates: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        name = str(function.get("name", "anonymous"))
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            frequency = float(block.get("frequency", 1.0))
            if frequency < threshold:
                candidates.append(
                    {
                        "function": name,
                        "block": str(block.get("name", "entry")),
                        "frequency": frequency,
                    }
                )
                blocks.append({**block, "outlined": True})
            else:
                blocks.append(dict(block))
        functions.append({**function, "blocks": blocks})
    langsys_result = LANGSYS_OUTLINING.run(
        {"data": {"cold_blocks": [item["block"] for item in candidates]}},
        operation="find_cold_region",
    )["result"]
    return {
        "module": {**module, "functions": functions},
        "cold_candidates": candidates,
        "threshold": threshold,
        "langsys": langsys_result,
    }


def _describe_call_graph(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    functions = {
        function.name: function
        for function in (_inline_function(item) for item in module_functions(data))
    }
    edges: list[list[str]] = []
    for function in functions.values():
        for site in function.call_sites():
            edges.append([site.caller, site.callee_name])
    graph: dict[str, Any] = {"edges": edges}
    if functions:
        call_graph = CallGraphBuilder.build(functions.values())
        graph["sccs"] = [sorted(component) for component in call_graph.sccs()]
        graph["recursive"] = sorted(
            name for name in functions if call_graph.is_recursive(name)
        )
        graph["leaves"] = sorted(name for name in functions if call_graph.is_leaf(name))
    return {"call_graph": graph}


KERNEL = make_kernel(
    "ilkern.transform.call_thread",
    category="transform",
    stage="middle",
    operations=("inline_calls", "thread_jumps", "outline_cold_region", "describe_call_graph"),
    input_types=("il_module", "call_graph", "profile_data"),
    output_types=("il_module", "inline_report", "call_graph"),
    description="Inline calls, thread jumps, outline cold regions, and describe call graphs via langsys.",
    metadata={
        "dependencies": [
            "domainlet.langsys.transformer.inline",
            "domainlet.langsys.transformer.jump_threading",
            "domainlet.langsys.transformer.outlining",
        ]
    },
    executor=dispatched(
        {
            "inline_calls": _inline_calls,
            "thread_jumps": _thread_jumps,
            "outline_cold_region": _outline_cold_region,
            "describe_call_graph": _describe_call_graph,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
