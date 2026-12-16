"""ILKERN analysis kernel: taint propagation over IL def-use chains."""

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
from domainlet.langsys.analyzer.taint import KERNEL as LANGSYS_TAINT

_SINK_OPS = {"store", "call", "invoke", "syscall", "return", "ret", "branch", "cond_br", "jnz"}


def _operand_names(instruction: Mapping[str, Any]) -> list[str]:
    operands = instruction.get("operands", instruction.get("args", []))
    return [str(item) for item in as_list(operands)]


def _op_of(instruction: Mapping[str, Any]) -> str:
    return str(instruction.get("op", instruction.get("opcode", "nop")))


def _collect_sources(data: Any, payload: Mapping[str, Any]) -> set[str]:
    declared = {str(item) for item in as_list(payload.get("sources", []))}
    for instruction in walk_instructions(data):
        if instruction.get("taint_source"):
            result = instruction.get("result")
            if result:
                declared.add(str(result))
        if _op_of(instruction) in {"input", "recv", "read", "load_tainted"}:
            result = instruction.get("result")
            if result:
                declared.add(str(result))
    return declared


def _propagate(data: Any, sources: set[str]) -> dict[str, list[str]]:
    taint: dict[str, list[str]] = {name: ["source"] for name in sources}
    changed = True
    while changed:
        changed = False
        for instruction in walk_instructions(data):
            result = str(instruction.get("result", ""))
            if not result:
                continue
            incoming = [
                f"via:{operand}"
                for operand in _operand_names(instruction)
                if operand in taint
            ]
            if incoming and result not in taint:
                taint[result] = incoming
                changed = True
    return taint


def _mark_sources(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    sources = _collect_sources(data, payload)
    return {"sources": sorted(sources), "total": len(sources)}


def _propagate_taint(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    sources = _collect_sources(data, payload)
    taint = _propagate(data, sources)
    return {
        "tainted": {name: sorted(set(reasons)) for name, reasons in taint.items()},
        "sources": sorted(sources),
        "total_tainted": len(taint),
    }


def _find_sinks(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    sources = _collect_sources(data, payload)
    taint = _propagate(data, sources)
    sinks: list[dict[str, Any]] = []
    for function in module_functions(data):
        function_name = str(function.get("name", "anonymous"))
        for block in as_list(function.get("blocks", [])):
            block_name = str(as_mapping(block).get("name", "entry"))
            for instruction in block_instructions(block):
                op = _op_of(instruction)
                if op not in _SINK_OPS:
                    continue
                tainted = [
                    operand
                    for operand in _operand_names(instruction)
                    if operand in taint
                ]
                if tainted:
                    sinks.append(
                        {
                            "function": function_name,
                            "block": block_name,
                            "op": op,
                            "tainted_operands": tainted,
                        }
                    )
    return {"sinks": sinks, "total": len(sinks)}


def _summarize_taint(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    sources = _collect_sources(data, payload)
    taint = _propagate(data, sources)
    langsys_result = LANGSYS_TAINT.run(
        {"data": {"tainted": sorted(taint)}}, operation="summarize"
    )["result"]
    return {
        "sources": sorted(sources),
        "tainted_count": len(taint),
        "sanitizers": sorted(
            str(instruction.get("result"))
            for instruction in walk_instructions(data)
            if _op_of(instruction) in {"sanitize", "clean", "untaint"} and instruction.get("result")
        ),
        "langsys": langsys_result,
    }


KERNEL = make_kernel(
    "ilkern.analysis.taint_flow",
    category="analysis",
    stage="middle",
    operations=("mark_sources", "propagate_taint", "find_sinks", "summarize_taint"),
    input_types=("il_module", "taint_sources"),
    output_types=("taint_table", "sink_report", "taint_summary"),
    description="Propagate taint from sources through ILKERN def-use chains to sinks.",
    metadata={"dependencies": ["domainlet.langsys.analyzer.taint", "domainlet.langsys.analyzer.dataflow"]},
    executor=dispatched(
        {
            "mark_sources": _mark_sources,
            "propagate_taint": _propagate_taint,
            "find_sinks": _find_sinks,
            "summarize_taint": _summarize_taint,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
