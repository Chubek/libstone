"""ILKERN typed IR kernel: type annotation, checks, and summaries."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.semantic.type_check import KERNEL as FEKERN_TYPE_CHECK
from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.analyzer.type_inference import TCon


def _type_name(value: Any) -> str:
    if isinstance(value, Mapping):
        return str(value.get("type", value.get("result_type", "unknown")))
    if isinstance(value, bool):
        return "bool"
    if isinstance(value, int):
        return "i64"
    if isinstance(value, float):
        return "f64"
    if isinstance(value, str):
        return "string"
    return "unknown"


def _infer_instruction_type(instruction: Mapping[str, Any], values: Mapping[str, str]) -> str:
    explicit = instruction.get("type", instruction.get("result_type"))
    if explicit:
        return str(explicit)
    opcode = str(instruction.get("op", instruction.get("opcode", "")))
    if opcode in {"eq", "ne", "lt", "le", "gt", "ge", "and", "or", "not"}:
        return "bool"
    if opcode in {"fadd", "fsub", "fmul", "fdiv"}:
        return "f64"
    if opcode in {"load", "store", "alloca"}:
        return str(instruction.get("memory_type", "ptr"))
    for operand in as_list(instruction.get("operands", instruction.get("args", []))):
        if str(operand) in values:
            return values[str(operand)]
    return _type_name(instruction.get("value", instruction.get("literal")))


def _annotate_types(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    values: dict[str, str] = {}
    typed_functions = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        blocks = []
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            instructions = []
            for raw_instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(raw_instruction)
                inferred = _infer_instruction_type(instruction, values)
                instruction["type"] = repr(TCon(inferred))
                if instruction.get("result"):
                    values[str(instruction["result"])] = instruction["type"]
                instructions.append(instruction)
            blocks.append({**block, "instructions": instructions})
        typed_functions.append({**function, "blocks": blocks})
    type_check = FEKERN_TYPE_CHECK.run({"data": module}, operation=FEKERN_TYPE_CHECK.operations[0])["result"]
    return {"module": {**module, "typed": True, "functions": typed_functions, "type_table": values}, "fekern_type_check": type_check}


def _infer_types(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    annotated = _annotate_types(data, payload, options)["module"]
    return {"type_table": annotated["type_table"], "typed_values": len(annotated["type_table"])}


def _check_typed_ir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    diagnostics = []
    values: dict[str, str] = {}
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            for raw_instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(raw_instruction)
                result = instruction.get("result")
                declared = str(instruction.get("type", instruction.get("result_type", "unknown")))
                for operand in as_list(instruction.get("operands", instruction.get("args", []))):
                    if isinstance(operand, str) and operand.startswith("%") and operand not in values:
                        diagnostics.append({"severity": "warning", "message": f"operand {operand!r} has no known type"})
                if result:
                    values[str(result)] = declared
    return {"valid": not any(item["severity"] == "error" for item in diagnostics), "diagnostics": diagnostics, "type_table": values}


KERNEL = make_kernel(
    "ilkern.typed.typed_ir",
    category="typed",
    stage="middle",
    operations=("infer_types", "annotate_types", "check_typed_ir"),
    input_types=("il_module", "type_constraints"),
    output_types=("typed_ir", "type_table", "diagnostics"),
    description="Infer and attach lightweight type metadata to ILKERN modules.",
    metadata={
        "dependencies": [
            "domainlet.langsys.analyzer.type_inference",
            "domainlet.fekern.semantic.type_check",
        ]
    },
    executor=dispatched(
        {
            "infer_types": _infer_types,
            "annotate_types": _annotate_types,
            "check_typed_ir": _check_typed_ir,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
