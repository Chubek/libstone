"""ILKERN backend kernel: IL-level performance profiling."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.schedule.resource_model import KERNEL as BEKERN_RESOURCE_MODEL
from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.interp.instruction_trace import KERNEL as LANGSYS_TRACE


def _profile_il(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    counts: dict[str, int] = {}
    blocks: dict[str, int] = {}
    instruction_count = 0
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            block_count = 0
            for raw_instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(raw_instruction)
                opcode = str(instruction.get("op", instruction.get("opcode", "nop")))
                counts[opcode] = counts.get(opcode, 0) + 1
                instruction_count += 1
                block_count += 1
            blocks[str(block.get("name", "entry"))] = block_count
    trace = LANGSYS_TRACE.run({"data": module}, operation=LANGSYS_TRACE.operations[0])["result"]
    resources = BEKERN_RESOURCE_MODEL.run({"instructions": [{"opcode": op} for op in counts]}, operation=BEKERN_RESOURCE_MODEL.operations[0])["result"]
    return {"instructions": instruction_count, "opcodes": counts, "blocks": blocks, "langsys_trace": trace, "bekern_resources": resources}


def _annotate_hot_paths(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    weights = as_mapping(payload.get("weights", module.get("weights", {})))
    threshold = float(payload.get("threshold", 1))
    hot_blocks = sorted(str(block) for block, weight in weights.items() if float(weight) >= threshold)
    return {"module": {**module, "hot_blocks": hot_blocks}, "hot_blocks": hot_blocks}


def _estimate_costs(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    profile = _profile_il(data, {}, {})
    op_cost = {
        "load": 3,
        "store": 3,
        "call": 10,
        "mul": 3,
        "div": 12,
        "branch": 2,
    }
    total = sum(count * op_cost.get(opcode, 1) for opcode, count in profile["opcodes"].items())
    return {"estimated_cycles": total, "opcodes": profile["opcodes"], "model": op_cost}


KERNEL = make_kernel(
    "ilkern.backend.perf_profile",
    category="backend",
    stage="analysis",
    operations=("profile_il", "annotate_hot_paths", "estimate_costs"),
    input_types=("il_module", "machine_ir", "profile_weights"),
    output_types=("profile_summary", "annotated_module", "cost_estimate"),
    description="Summarize IL instruction mix, hot paths, and simple performance costs.",
    metadata={
        "dependencies": [
            "domainlet.langsys.interp.instruction_trace",
            "domainlet.bekern.schedule.resource_model",
        ]
    },
    executor=dispatched(
        {
            "profile_il": _profile_il,
            "annotate_hot_paths": _annotate_hot_paths,
            "estimate_costs": _estimate_costs,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
