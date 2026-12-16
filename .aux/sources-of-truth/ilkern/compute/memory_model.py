"""ILKERN compute kernel: compute memory-space and barrier lowering."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.compute._backend import flattened_instructions, normalize_module, run_backend, target_from_payload

_SPACE_ALIASES = {
    "device": "global",
    "global": "global",
    "storage": "global",
    "shared": "workgroup",
    "groupshared": "workgroup",
    "lds": "workgroup",
    "local": "private",
    "private": "private",
    "constant": "constant",
    "uniform": "constant",
    "texture": "resource",
    "image": "resource",
    "sampler": "resource",
}


def _space(value: Any) -> str:
    key = str(value or "global").lower()
    return _SPACE_ALIASES.get(key, key)


def _normalize_memory_model(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    target = target_from_payload(payload, module)
    operations = []
    for index, instruction in enumerate(flattened_instructions(module) or as_list(payload.get("memory_ops", []))):
        item = as_mapping(instruction)
        opcode = str(item.get("op", item.get("opcode", "")))
        if opcode in {"load", "store", "atomic", "barrier", "texture", "sample", "image_load", "image_store"}:
            operations.append({**item, "index": index, "address_space": _space(item.get("address_space", item.get("space")))})
    return {"target": target, "memory_ops": operations, "count": len(operations)}


def _plan_barriers(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    model = _normalize_memory_model(data, payload, options)
    barriers = []
    for item in model["memory_ops"]:
        if str(item.get("op", item.get("opcode", ""))) in {"barrier", "workgroup_barrier", "memory_barrier"}:
            barriers.append(
                {
                    "index": item["index"],
                    "scope": item.get("scope", "workgroup"),
                    "semantics": item.get("semantics", "acquire_release"),
                    "target": model["target"],
                }
            )
    return {**model, "barriers": barriers}


def _lower_memory_ops(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    model = _plan_barriers(data, payload, options)
    result = run_backend(model["target"], "memory", model)
    barrier_result = run_backend(model["target"], "barrier", model) if model["barriers"] else None
    return {**model, "backend": result, "barrier_backend": barrier_result}


KERNEL = make_kernel(
    "ilkern.compute.memory_model",
    category="compute",
    stage="backend-bridge",
    operations=("normalize_memory_model", "plan_barriers", "lower_memory_ops"),
    input_types=("compute_ir", "memory_ops", "il_module"),
    output_types=("memory_model", "barrier_plan", "backend_result"),
    description="Normalize compute memory spaces and lower memory/barrier operations to target backends.",
    metadata={"targets": ["spirv", "directx", "amdgpu", "nvptx"]},
    executor=dispatched(
        {
            "normalize_memory_model": _normalize_memory_model,
            "plan_barriers": _plan_barriers,
            "lower_memory_ops": _lower_memory_ops,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
