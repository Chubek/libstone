"""ILKERN backend kernel: scheduling suites bridged to bekern."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.schedule.hazard_recognition import KERNEL as BEKERN_HAZARDS
from domainlet.bekern.schedule.list_scheduling import KERNEL as BEKERN_LIST
from domainlet.bekern.schedule.modulo_scheduling import KERNEL as BEKERN_MODULO
from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    dispatched,
    ensure_instruction,
    ensure_module,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel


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


def _scheduling_payload(data: Any, payload: Mapping[str, Any]) -> dict[str, Any]:
    request = as_mapping(data)
    machine_payload: dict[str, Any] = {
        "instructions": request.get("instructions") or _machine_instructions(data),
        "latency": int(request.get("latency", payload.get("latency", 1))),
    }
    for key in ("issue_width", "recurrence_ii", "unroll_factor"):
        if key in request:
            machine_payload[key] = int(request[key])
        elif key in payload:
            machine_payload[key] = int(payload[key])
    return machine_payload


def _schedule_list(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _scheduling_payload(data, payload)
    result = BEKERN_LIST.run(machine_payload, operation="schedule_dag")["result"]
    return {"schedule": result}


def _prioritize_ready(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _scheduling_payload(data, payload)
    result = BEKERN_LIST.run(machine_payload, operation="prioritize_ready_ops")["result"]
    return {"ready": result}


def _schedule_modulo(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _scheduling_payload(data, payload)
    result = BEKERN_MODULO.run(machine_payload, operation="compute_ii")["result"]
    return {"modulo": result}


def _detect_hazards(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _scheduling_payload(data, payload)
    result = BEKERN_HAZARDS.run(machine_payload, operation="detect_data_hazards")["result"]
    structural = BEKERN_HAZARDS.run(machine_payload, operation="detect_structural_hazards")["result"]
    return {"data_hazards": result, "structural_hazards": structural}


def _insert_stalls(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _scheduling_payload(data, payload)
    result = BEKERN_HAZARDS.run(machine_payload, operation="insert_stalls")["result"]
    return {"machine_ir": result}


def _emit_schedule(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    machine_payload = _scheduling_payload(data, payload)
    result = BEKERN_LIST.run(machine_payload, operation="emit_schedule")["result"]
    return {"emitted": result}


KERNEL = make_kernel(
    "ilkern.backend.schedule_suite",
    category="backend",
    stage="scheduling",
    operations=(
        "schedule_list",
        "prioritize_ready",
        "schedule_modulo",
        "detect_hazards",
        "insert_stalls",
        "emit_schedule",
    ),
    input_types=("il_module", "machine_ir", "latency_model"),
    output_types=("schedule", "hazard_report", "machine_ir"),
    description="Expose list scheduling, modulo scheduling, and hazard handling as ILKERN operations.",
    metadata={
        "dependencies": [
            "domainlet.bekern.schedule.list_scheduling",
            "domainlet.bekern.schedule.modulo_scheduling",
            "domainlet.bekern.schedule.hazard_recognition",
        ]
    },
    executor=dispatched(
        {
            "schedule_list": _schedule_list,
            "prioritize_ready": _prioritize_ready,
            "schedule_modulo": _schedule_modulo,
            "detect_hazards": _detect_hazards,
            "insert_stalls": _insert_stalls,
            "emit_schedule": _emit_schedule,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
