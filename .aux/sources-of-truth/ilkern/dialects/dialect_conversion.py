"""ILKERN dialect kernel: dialect conversion with legality checks."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.isel.legalization import KERNEL as BEKERN_LEGALIZATION
from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    block_instructions,
    dispatched,
    ensure_block,
    ensure_module,
    walk_instructions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.core.il_dialect import KERNEL as CORE_DIALECT


def _conversion_of(data: Any, payload: Mapping[str, Any]) -> dict[str, Any]:
    request = as_mapping(data)
    conversion = request.get("conversion")
    if isinstance(conversion, Mapping):
        return as_mapping(conversion)
    if isinstance(payload.get("conversion"), Mapping):
        return as_mapping(payload["conversion"])
    return request


def _declare_conversion(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    conversion = _conversion_of(data, payload)
    source = str(conversion.get("source_dialect", conversion.get("source", "")))
    target = str(conversion.get("target_dialect", conversion.get("target", "")))
    if not source or not target:
        raise ValueError("declare_conversion requires source_dialect and target_dialect")
    op_map = as_mapping(conversion.get("op_map", conversion.get("operations", {})))
    type_map = as_mapping(conversion.get("type_map", conversion.get("types", {})))
    declared = {
        "source": source,
        "target": target,
        "op_map": {str(key): as_mapping(value) for key, value in op_map.items()},
        "type_map": {str(key): str(value) for key, value in type_map.items()},
        "illegal": [str(item) for item in as_list(conversion.get("illegal", []))],
    }
    return {"conversion": declared}


def _convert_module(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    conversion = _declare_conversion(data, payload, _options)["conversion"]
    source = conversion["source"]
    target = conversion["target"]
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    diagnostics: list[dict[str, Any]] = []
    converted = 0
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                dialect = str(instruction.get("dialect", source))
                op = str(instruction.get("op", instruction.get("opcode", "nop")))
                if dialect != source:
                    instructions.append(dict(instruction))
                    continue
                updated = dict(instruction)
                if op in conversion["illegal"]:
                    diagnostics.append(
                        {
                            "severity": "error",
                            "code": "illegal-op",
                            "message": f"operation {op!r} is illegal in the {target} dialect",
                        }
                    )
                    updated["dialect"] = target
                elif op in conversion["op_map"]:
                    mapping = conversion["op_map"][op]
                    updated["op"] = str(mapping.get("op", mapping.get("to", op)))
                    updated["dialect"] = target
                    converted += 1
                else:
                    updated["dialect"] = target
                    converted += 1
                if "type" in updated and str(updated["type"]) in conversion["type_map"]:
                    updated["type"] = conversion["type_map"][str(updated["type"])]
                instructions.append(updated)
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    core_result = CORE_DIALECT.run(
        {"data": {"name": target, "operations": {}}}, operation="describe_dialect"
    )["result"]
    return {
        "module": {**module, "functions": functions},
        "converted": converted,
        "diagnostics": diagnostics,
        "conversion": conversion,
        "core_dialect": core_result,
    }


def _convert_types(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    conversion = _declare_conversion(data, payload, _options)["conversion"]
    type_map = conversion["type_map"]
    if not type_map:
        raise ValueError("convert_types requires a non-empty type_map")
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    mapped = 0
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            instructions: list[dict[str, Any]] = []
            for instruction in block_instructions(block):
                updated = dict(instruction)
                for key in ("type", "result_type"):
                    if key in updated and str(updated[key]) in type_map:
                        updated[key] = type_map[str(updated[key])]
                        mapped += 1
                instructions.append(updated)
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    return {"module": {**module, "functions": functions}, "mapped_types": mapped}


def _check_legality(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    conversion = _declare_conversion(data, payload, _options)["conversion"]
    illegal = set(conversion["illegal"])
    op_map = set(conversion["op_map"])
    report: list[dict[str, Any]] = []
    for instruction in walk_instructions(data):
        op = str(instruction.get("op", instruction.get("opcode", "nop")))
        if op in illegal:
            report.append({"op": op, "status": "illegal"})
        elif op in op_map:
            report.append({"op": op, "status": "converted"})
        else:
            report.append({"op": op, "status": "passthrough"})
    bekern_result = BEKERN_LEGALIZATION.run(
        {"data": {"instructions": [item["op"] for item in report]}},
        operation="legalize_ir",
    )["result"]
    return {
        "legality": report,
        "illegal_count": sum(1 for item in report if item["status"] == "illegal"),
        "bekern": bekern_result,
    }


KERNEL = make_kernel(
    "ilkern.dialects.dialect_conversion",
    category="dialects",
    stage="development",
    operations=("declare_conversion", "convert_module", "convert_types", "check_legality"),
    input_types=("il_module", "dialect_spec", "conversion_spec"),
    output_types=("il_module", "conversion_report", "legality_report"),
    description="Convert modules between dialects with operation mappings, type conversion, and legality checks.",
    metadata={
        "dependencies": [
            "domainlet.ilkern.core.il_dialect",
            "domainlet.bekern.isel.legalization",
        ]
    },
    executor=dispatched(
        {
            "declare_conversion": _declare_conversion,
            "convert_module": _convert_module,
            "convert_types": _convert_types,
            "check_legality": _check_legality,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
