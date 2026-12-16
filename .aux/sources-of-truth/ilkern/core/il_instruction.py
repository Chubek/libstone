"""ILKERN core kernel: instruction construction and retagging."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _make_instruction(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    instruction = as_mapping(data)
    instruction.setdefault("op", instruction.get("op", payload.get("op", "nop")))
    instruction.setdefault("operands", as_list(instruction.get("operands", payload.get("operands", []))))
    instruction.setdefault("result", instruction.get("result", payload.get("result", "")))
    instruction.setdefault("flags", {})
    return {"instruction": instruction}


def _set_opcode(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    instruction = as_mapping(data)
    instruction["op"] = payload.get("op", instruction.get("op", "nop"))
    return {"instruction": instruction}


def _bind_operands(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    instruction = as_mapping(data)
    operands = payload.get("operands", instruction.get("operands", []))
    instruction["operands"] = as_list(operands)
    return {"instruction": instruction}


def _set_flags(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    instruction = as_mapping(data)
    flags = as_mapping(payload.get("flags", instruction.get("flags", {})))
    instruction["flags"] = {str(key): value for key, value in flags.items()}
    return {"instruction": instruction}


def _clone_instruction(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    instruction = as_mapping(data)
    return {"instruction": instruction, "clone": instruction}


KERNEL = make_kernel(
    "ilkern.core.il_instruction",
    category="core",
    stage="representation",
    operations=("make_instruction", "set_opcode", "bind_operands", "set_flags", "clone_instruction"),
    input_types=("instruction_spec", "operands"),
    output_types=("il_instruction",),
    description="Build an instruction-like micro-program that profiles can later specialize.",
    metadata={"dependencies": ["domainlet.fekern.ast.schema", "domainlet.langsys.ir.cfg_builder", "domainlet.bekern.isel.instruction_selection"]},
    executor=dispatched(
        {
            "make_instruction": _make_instruction,
            "set_opcode": _set_opcode,
            "bind_operands": _bind_operands,
            "set_flags": _set_flags,
            "clone_instruction": _clone_instruction,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
