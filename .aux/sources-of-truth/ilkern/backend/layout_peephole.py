"""ILKERN backend kernel: code layout and machine peepholes bridged to bekern."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.layout.block_placement import KERNEL as BEKERN_PLACEMENT
from domainlet.bekern.layout.function_splitting import KERNEL as BEKERN_SPLITTING
from domainlet.bekern.layout.tail_duplication import KERNEL as BEKERN_TAIL_DUP
from domainlet.bekern.peephole.branch_folding import KERNEL as BEKERN_BRANCH_FOLD
from domainlet.bekern.peephole.machine_cse import KERNEL as BEKERN_MACHINE_CSE
from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    dispatched,
    ensure_instruction,
    ensure_module,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel


def _layout_payload(data: Any, payload: Mapping[str, Any]) -> dict[str, Any]:
    request = as_mapping(data)
    blocks: list[dict[str, Any]] = []
    entry: str | None = None
    if isinstance(request.get("blocks"), list):
        for raw_block in as_list(request.get("blocks", [])):
            block = as_mapping(raw_block)
            blocks.append(
                {
                    "name": str(block.get("name", f"block{len(blocks)}")),
                    "successors": [
                        str(item) for item in as_list(block.get("successors", []))
                    ],
                    "frequency": float(block.get("frequency", block.get("weight", 1.0))),
                }
            )
        entry = str(request["entry"]) if request.get("entry") else None
    else:
        for function in module_functions(request):
            for raw_block in as_list(function.get("blocks", [])):
                block = as_mapping(raw_block)
                blocks.append(
                    {
                        "name": str(block.get("name", f"block{len(blocks)}")),
                        "successors": [
                            str(item) for item in as_list(block.get("successors", []))
                        ],
                        "frequency": float(
                            block.get(
                                "frequency",
                                as_mapping(request.get("weights", {})).get(
                                    str(block.get("name", "")), 1.0
                                ),
                            )
                        ),
                    }
                )
            if entry is None:
                entry = str(function.get("entry", "entry"))
    machine_payload: dict[str, Any] = {"blocks": blocks}
    if entry:
        machine_payload["entry"] = entry
    if "cold_threshold" in payload:
        machine_payload["cold_threshold"] = float(payload["cold_threshold"])
    return machine_payload


def _machine_instructions(data: Any) -> list[dict[str, Any]]:
    instructions: list[dict[str, Any]] = []
    for function in module_functions(data):
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            for raw_instruction in as_list(block.get("instructions", [])):
                instruction = ensure_instruction(raw_instruction)
                record: dict[str, Any] = {
                    "opcode": str(instruction.get("op", instruction.get("opcode", "nop"))),
                    "args": [
                        str(item)
                        for item in as_list(instruction.get("operands", instruction.get("args", [])))
                    ],
                }
                result = instruction.get("result")
                if result:
                    record["defs"] = [str(result)]
                instructions.append(record)
    return instructions


def _layout_blocks(data: Any, payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    layout = _layout_payload(data, payload)
    blocks = layout["blocks"]
    request = as_mapping(data)
    raw_blocks = request.get("blocks") if isinstance(request.get("blocks"), list) else []
    for raw_block in as_list(raw_blocks):
        block = as_mapping(raw_block)
        condition = block.get("condition_literal", block.get("condition"))
        if condition is None:
            continue
        for candidate in blocks:
            if candidate["name"] == str(block.get("name", "")):
                candidate["condition_literal"] = condition
    return blocks


def _place_blocks(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _layout_payload(data, payload)
    result = BEKERN_PLACEMENT.run(machine_payload, operation="reorder_basic_blocks")["result"]
    fallthrough = BEKERN_PLACEMENT.run(machine_payload, operation="compute_fallthrough")["result"]
    return {"placement": result, "fallthrough": fallthrough}


def _duplicate_tails(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _layout_payload(data, payload)
    result = BEKERN_TAIL_DUP.run(machine_payload, operation="find_tails")["result"]
    return {"tails": result}


def _split_hot_cold(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _layout_payload(data, payload)
    result = BEKERN_SPLITTING.run(machine_payload, operation="hot_cold_split")["result"]
    return {"partition": result}


def _fold_branches(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    blocks = _layout_blocks(data, payload)
    machine_payload = {"blocks": blocks, "entry": str(payload.get("entry", blocks[0]["name"] if blocks else "entry"))}
    result = BEKERN_BRANCH_FOLD.run(machine_payload, operation="fold_branch")["result"]
    return {"machine_ir": result}


def _eliminate_unreachable(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    blocks = _layout_blocks(data, payload)
    machine_payload = {"blocks": blocks, "entry": str(payload.get("entry", blocks[0]["name"] if blocks else "entry"))}
    result = BEKERN_BRANCH_FOLD.run(machine_payload, operation="eliminate_unreachable")["result"]
    return {"machine_ir": result}


def _eliminate_machine_cse(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = {"instructions": _machine_instructions(data)}
    result = BEKERN_MACHINE_CSE.run(machine_payload, operation="replace_cse")["result"]
    return {"machine_ir": result}


KERNEL = make_kernel(
    "ilkern.backend.layout_peephole",
    category="backend",
    stage="layout",
    operations=(
        "place_blocks",
        "duplicate_tails",
        "split_hot_cold",
        "fold_branches",
        "eliminate_unreachable",
        "eliminate_machine_cse",
    ),
    input_types=("il_module", "machine_ir", "block_frequencies"),
    output_types=("machine_ir", "block_layout", "hot_cold_partition"),
    description="Expose block placement, tail duplication, hot/cold splitting, and machine peepholes as ILKERN operations.",
    metadata={
        "dependencies": [
            "domainlet.bekern.layout.block_placement",
            "domainlet.bekern.layout.tail_duplication",
            "domainlet.bekern.layout.function_splitting",
            "domainlet.bekern.peephole.branch_folding",
            "domainlet.bekern.peephole.machine_cse",
        ]
    },
    executor=dispatched(
        {
            "place_blocks": _place_blocks,
            "duplicate_tails": _duplicate_tails,
            "split_hot_cold": _split_hot_cold,
            "fold_branches": _fold_branches,
            "eliminate_unreachable": _eliminate_unreachable,
            "eliminate_machine_cse": _eliminate_machine_cse,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
