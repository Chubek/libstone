"""ILKERN transform kernel: loop-invariant code motion and unswitching."""

from __future__ import annotations

import itertools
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
    walk_instructions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.transformer.licm import (
    BasicBlock as LicmBlock,
    DominatorTree as LicmDominators,
    FunctionIR as LicmFunction,
    InvariantAnalyzer,
    LICMPass,
    LoopDetector,
    PureArithmeticPolicy,
    PreHeaderBuilder,
)
from domainlet.langsys.transformer.loop_unswitch import KERNEL as LANGSYS_UNSWITCH

_CALL_OPS = {"call", "invoke", "syscall"}
_LOAD_OPS = {"load", "load_ptr", "deref"}
_STORE_OPS = {"store", "store_ptr"}
_COPY_OPS = {"copy", "mov", "gep", "ptrtoint", "inttoptr", "bitcast"}
_BRANCH_OPS = {"branch", "cond_br", "jnz"}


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
        record["args"] = operands[1:] if not (instruction.get("callee") or instruction.get("fn")) else operands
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
            record["phi_srcs"][block] = str(incoming.get("value", incoming.get("arg", "")))
    elif op == "const":
        if "value" in instruction or "literal" in instruction:
            record["src1"] = str(instruction.get("value", instruction.get("literal")))
    else:
        if len(operands) >= 1:
            record["src1"] = operands[0]
        if len(operands) >= 2:
            record["src2"] = operands[1]
        if op in _COPY_OPS and operands:
            record["src"] = operands[0]
    return record


def _terminator_of(block: Mapping[str, Any], successors: list[str]) -> dict[str, Any] | None:
    raw = block.get("terminator")
    if isinstance(raw, Mapping):
        return dict(raw)
    if len(successors) == 1:
        return {"op": "jump", "target": successors[0]}
    if len(successors) == 2:
        condition = block.get("condition", "%cond")
        return {
            "op": "branch",
            "cond": str(condition),
            "true_target": successors[0],
            "false_target": successors[1],
        }
    return None


def _licm_function(function: Mapping[str, Any]) -> LicmFunction:
    name = str(function.get("name", "anonymous"))
    params = [str(item) for item in as_list(function.get("params", []))]
    entry = str(function.get("entry", "entry"))
    blocks: dict[str, LicmBlock] = {}
    successors_of: dict[str, list[str]] = {}
    for raw_block in as_list(function.get("blocks", [])):
        block = ensure_block(raw_block)
        label = str(block.get("name", f"bb{len(blocks)}"))
        successors = [str(item) for item in as_list(block.get("successors", []))]
        successors_of[label] = successors
        blocks[label] = LicmBlock(
            label=label,
            instructions=[
                _three_address(ensure_instruction(item))
                for item in as_list(block.get("instructions", []))
            ],
            terminator=_terminator_of(block, successors),
            predecessors=[],
            successors=successors,
        )
    for label, successors in successors_of.items():
        for successor in successors:
            if successor in blocks:
                blocks[successor].predecessors.append(label)
    return LicmFunction(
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
        instruction["callee"] = str(record.get("fn", record.get("callee", "unknown")))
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
    elif op == "const":
        instruction["value"] = record.get("src1")
    else:
        operands = [
            record.get(key)
            for key in ("src", "ptr", "src1", "src2", "val", "cond")
            if record.get(key) is not None
        ]
        instruction["operands"] = [str(item) for item in operands]
    return instruction


def _serialize_function(function: LicmFunction) -> dict[str, Any]:
    blocks: list[dict[str, Any]] = []
    for label, block in function.blocks.items():
        successors: list[str] = []
        terminator = block.terminator
        if isinstance(terminator, Mapping):
            op = str(terminator.get("op", ""))
            if op == "jump":
                successors = [str(terminator.get("target", ""))]
            elif op in ("branch", "cond_br"):
                successors = [
                    str(terminator.get("true_target", "")),
                    str(terminator.get("false_target", "")),
                ]
        else:
            successors = list(block.successors)
        blocks.append(
            {
                "name": label,
                "instructions": [_from_three_address(item) for item in block.instructions],
                "successors": successors,
                **({"terminator": dict(terminator)} if isinstance(terminator, Mapping) else {}),
            }
        )
    return {"name": function.name, "params": list(function.params), "blocks": blocks, "entry": function.entry}


def _hoist_report(report: Any) -> dict[str, Any]:
    records = [
        {
            "function": record.function,
            "loop_header": record.loop_header,
            "target_preheader": record.target_preheader,
            "var_dest": record.var_dest,
            "op": record.op,
            "speculative": record.speculative,
        }
        for record in report.records
    ]
    return {
        "hoisted_count": report.hoisted_count,
        "loops_processed": report.loops_processed,
        "preheaders_created": report.preheaders_created,
        "records": records,
    }


def _find_invariants(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    policy = PureArithmeticPolicy()
    report: dict[str, Any] = {}
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        adapted = _licm_function(function)
        dom = LicmDominators.build(adapted)
        forest = LoopDetector.detect(adapted, dom)
        invariants: list[dict[str, Any]] = []
        for loop in forest.loops.values():
            for block_label, index, instr in InvariantAnalyzer.find_invariants(adapted, loop, policy):
                invariants.append(
                    {
                        "block": block_label,
                        "index": index,
                        "op": instr.get("op", "nop"),
                        "dest": instr.get("dest", ""),
                        "loop_header": loop.header,
                    }
                )
        report[name] = invariants
    return {"invariants": report, "total": sum(len(items) for items in report.values())}


def _hoist_invariants(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions = [_licm_function(item) for item in module_functions(module)]
    pass_result = LICMPass().run_on_module(functions)
    return {
        "module": {
            **module,
            "functions": [_serialize_function(function) for function in functions],
        },
        "report": _hoist_report(pass_result),
    }


def _ensure_preheader(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    created: list[dict[str, Any]] = []
    for function in module_functions(module):
        adapted = _licm_function(function)
        dom = LicmDominators.build(adapted)
        forest = LoopDetector.detect(adapted, dom)
        counter = itertools.count()
        for loop in forest.loops.values():
            preheader = PreHeaderBuilder.ensure_pre_header(adapted, loop, counter)
            created.append(
                {
                    "function": adapted.name,
                    "header": loop.header,
                    "preheader": preheader,
                }
            )
        functions.append(_serialize_function(adapted))
    return {
        "module": {**module, "functions": functions},
        "preheaders": created,
    }


def _unswitch_loop(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    candidates: list[dict[str, Any]] = []
    for function in module_functions(module):
        name = str(function.get("name", "anonymous"))
        adapted = _licm_function(function)
        dom = LicmDominators.build(adapted)
        forest = LoopDetector.detect(adapted, dom)
        defined_outside: dict[str, str] = {}
        for label, block in adapted.blocks.items():
            for instruction in block.instructions:
                dest = instruction.get("dest")
                if dest:
                    defined_outside[str(dest)] = label
        for loop in forest.loops.values():
            for label in loop.body:
                if label not in adapted.blocks:
                    continue
                for instruction in adapted.blocks[label].instructions:
                    if str(instruction.get("op", "")) not in _BRANCH_OPS and "cond" not in instruction:
                        continue
                    condition = instruction.get("cond")
                    if condition is None:
                        continue
                    origin = defined_outside.get(str(condition))
                    if origin is not None and origin not in loop.body:
                        candidates.append(
                            {
                                "function": name,
                                "loop_header": loop.header,
                                "block": label,
                                "condition": str(condition),
                                "defined_outside": origin,
                            }
                        )
    langsys_result = LANGSYS_UNSWITCH.run(
        {"data": {"candidates": candidates}}, operation="find_invariant_condition"
    )["result"]
    return {
        "unswitch_candidates": candidates,
        "total": len(candidates),
        "langsys": langsys_result,
    }


KERNEL = make_kernel(
    "ilkern.transform.loop_hoist",
    category="transform",
    stage="middle",
    operations=("find_invariants", "hoist_invariants", "ensure_preheader", "unswitch_loop"),
    input_types=("il_module", "loop_info"),
    output_types=("il_module", "licm_report", "unswitch_candidates"),
    description="Hoist loop invariants, create preheaders, and detect unswitching candidates via langsys LICM.",
    metadata={
        "dependencies": [
            "domainlet.langsys.transformer.licm",
            "domainlet.langsys.transformer.loop_unswitch",
            "domainlet.langsys.optimization.loop_peeling",
        ]
    },
    executor=dispatched(
        {
            "find_invariants": _find_invariants,
            "hoist_invariants": _hoist_invariants,
            "ensure_preheader": _ensure_preheader,
            "unswitch_loop": _unswitch_loop,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
