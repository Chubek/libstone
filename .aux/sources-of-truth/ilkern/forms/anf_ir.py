"""ILKERN form kernel: A-normal form conversion."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.rewrite.term_rewrite import KERNEL as FEKERN_REWRITE
from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


def _to_anf(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    rewritten = FEKERN_REWRITE.run({"data": module}, operation="normalize_terms")["result"]
    functions: list[dict[str, Any]] = []
    temp_index = 0

    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        lets: list[dict[str, Any]] = []
        tail: dict[str, Any] = {"op": "unit", "operands": []}
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            for raw_instruction in as_list(block.get("instructions", [])):
                instruction = as_mapping(raw_instruction)
                name = str(instruction.get("result") or f"%anf{temp_index}")
                temp_index += 1
                lets.append(
                    {
                        "name": name,
                        "value": {
                            "op": instruction.get("op", instruction.get("opcode", "nop")),
                            "operands": as_list(instruction.get("operands", instruction.get("args", []))),
                            "type": instruction.get("type", instruction.get("result_type", "unknown")),
                        },
                    }
                )
                tail = {"op": "var", "name": name}
        functions.append({"name": function.get("name", "anonymous"), "params": as_list(function.get("params", [])), "lets": lets, "tail": tail})
    return {"module": {"profile": "anf", "functions": functions}, "fekern_rewrite": rewritten}


def _from_anf(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    functions: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        instructions = []
        for binding in as_list(function.get("lets", [])):
            binding = as_mapping(binding)
            value = as_mapping(binding.get("value", {}))
            instructions.append(
                {
                    "op": value.get("op", "nop"),
                    "operands": as_list(value.get("operands", [])),
                    "result": binding.get("name", ""),
                    "type": value.get("type", "unknown"),
                }
            )
        functions.append({"name": function.get("name", "anonymous"), "blocks": [{"name": "entry", "instructions": instructions}]})
    return {"module": {"functions": functions}}


def _verify_anf(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    diagnostics = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        seen: set[str] = set()
        for binding in as_list(function.get("lets", [])):
            binding = as_mapping(binding)
            name = str(binding.get("name", ""))
            if not name:
                diagnostics.append({"severity": "error", "message": "ANF binding is missing a name"})
            if name in seen:
                diagnostics.append({"severity": "error", "message": f"duplicate ANF binding {name!r}"})
            seen.add(name)
    return {"valid": not diagnostics, "diagnostics": diagnostics}


KERNEL = make_kernel(
    "ilkern.forms.anf_ir",
    category="form",
    stage="middle",
    operations=("to_anf", "from_anf", "verify_anf"),
    input_types=("il_module", "expression_tree"),
    output_types=("anf_module", "il_module", "diagnostics"),
    description="Convert ILKERN modules to and from A-normal form bindings.",
    metadata={"dependencies": ["domainlet.fekern.rewrite.term_rewrite"]},
    executor=dispatched({"to_anf": _to_anf, "from_anf": _from_anf, "verify_anf": _verify_anf}),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
