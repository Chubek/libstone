"""ILKERN compute IR feature: SIMT structure, address spaces, and backend bridges."""

from __future__ import annotations

from importlib import import_module
from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


_ADDRESS_SPACE_ALIASES = {
    "global": "global",
    "device": "global",
    "storage": "global",
    "shared": "workgroup",
    "groupshared": "workgroup",
    "local": "private",
    "private": "private",
    "constant": "constant",
    "uniform": "constant",
    "texture": "resource",
    "sampler": "resource",
    "image": "resource",
    "uav": "resource",
    "srv": "resource",
}

_TARGET_KERNELS = {
    "spirv": "domainlet.bekern.arch.spirv_compute",
    "spv": "domainlet.bekern.arch.spirv_compute",
    "directx": "domainlet.bekern.arch.directx_compute",
    "dxil": "domainlet.bekern.arch.directx_compute",
    "dxbc": "domainlet.bekern.arch.directx_compute",
    "amdgpu": "domainlet.bekern.arch.amdgpu_compute",
    "gcn": "domainlet.bekern.arch.amdgpu_compute",
    "nvptx": "domainlet.bekern.arch.nvptx_compute",
    "ptx": "domainlet.bekern.arch.nvptx_compute",
    "cuda": "domainlet.bekern.arch.nvptx_compute",
}


def _target(payload: Mapping[str, Any], module: Mapping[str, Any]) -> str:
    value = payload.get("target", module.get("target", module.get("backend", "spirv")))
    return str(value).lower().replace("-", "").replace("_", "")


def _normalize_space(value: Any) -> str:
    return _ADDRESS_SPACE_ALIASES.get(str(value or "global").lower(), str(value or "global").lower())


def _copy_functions_with_instructions(module: Mapping[str, Any], transform) -> list[dict[str, Any]]:
    functions = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        blocks = []
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            instructions = [transform(as_mapping(item)) for item in as_list(block.get("instructions", []))]
            blocks.append({**block, "instructions": instructions})
        functions.append({**function, "blocks": blocks})
    return functions


def _normalize_compute_ir(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    target = _target(payload, module)
    compute = as_mapping(module.get("compute"))
    compute.setdefault("target", target)
    compute.setdefault("dimensions", as_list(payload.get("dimensions", compute.get("dimensions", [1, 1, 1]))))
    compute.setdefault("address_spaces", ["global", "workgroup", "private", "constant", "resource"])
    compute.setdefault("execution", "simt")
    return {"module": {**module, "compute": compute, "target": target}, "target": target}


def _annotate_address_spaces(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    normalized = _normalize_compute_ir(data, payload, {})["module"]

    def transform(instruction: Mapping[str, Any]) -> dict[str, Any]:
        opcode = str(instruction.get("op", instruction.get("opcode", "")))
        if opcode in {"load", "store", "atomic", "barrier", "texture", "sample", "image_load", "image_store"}:
            return {**instruction, "address_space": _normalize_space(instruction.get("address_space", instruction.get("space")))}
        return dict(instruction)

    return {"module": {**normalized, "functions": _copy_functions_with_instructions(normalized, transform)}}


def _lower_simt(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    annotated = _annotate_address_spaces(data, payload, {})["module"]
    target = _target(payload, annotated)
    prefix = {"spirv": "spv", "spv": "spv", "directx": "dxil", "dxil": "dxil", "amdgpu": "amdgpu", "gcn": "amdgpu", "nvptx": "ptx", "ptx": "ptx"}.get(target, target)

    def transform(instruction: Mapping[str, Any]) -> dict[str, Any]:
        opcode = str(instruction.get("op", instruction.get("opcode", "nop")))
        lowered = {**instruction, "target": target, "simt": True}
        if opcode in {"barrier", "workgroup_barrier"}:
            lowered["op"] = f"{prefix}.barrier"
        elif opcode in {"lane_id", "thread_id", "group_id", "subgroup_id"}:
            lowered["op"] = f"{prefix}.{opcode}"
        elif opcode in {"load", "store", "atomic"}:
            lowered["op"] = f"{prefix}.{opcode}.{_normalize_space(instruction.get('address_space', instruction.get('space')))}"
        return lowered

    return {"module": {**annotated, "functions": _copy_functions_with_instructions(annotated, transform)}, "target": target}


def _build_resource_model(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    compute = as_mapping(module.get("compute", payload.get("compute", {})))
    threads = as_list(payload.get("threads_per_group", compute.get("threads_per_group", [1, 1, 1])))
    normalized_threads = [int(item) for item in (threads + [1, 1, 1])[:3]]
    wave_size = int(payload.get("wave_size", compute.get("wave_size", 32)))
    total_threads = normalized_threads[0] * normalized_threads[1] * normalized_threads[2]
    return {
        "threads_per_group": normalized_threads,
        "total_threads": total_threads,
        "wave_size": wave_size,
        "waves_per_group": (total_threads + wave_size - 1) // wave_size,
        "shared_memory_bytes": int(payload.get("shared_memory_bytes", compute.get("shared_memory_bytes", 0))),
    }


def _flatten_instructions(module: Mapping[str, Any]) -> list[dict[str, Any]]:
    instructions = []
    for raw_function in as_list(module.get("functions", [])):
        for raw_block in as_list(as_mapping(raw_function).get("blocks", [])):
            instructions.extend(as_mapping(item) for item in as_list(as_mapping(raw_block).get("instructions", [])))
    return instructions


def _bridge_compute_backend(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    lowered = _lower_simt(data, payload, options)
    target = _target(payload, lowered["module"])
    module_name = _TARGET_KERNELS.get(target)
    if module_name is None:
        return {"target": target, "backend": None, "lowered": lowered, "diagnostics": [{"severity": "warning", "message": f"no compute backend for {target}"}]}
    kernel = import_module(module_name).KERNEL
    operation = str(payload.get("backend_operation", kernel.operations[0]))
    backend = kernel.run({"instructions": _flatten_instructions(lowered["module"]), "target": target}, operation=operation)["result"]
    return {"target": target, "backend": backend, "lowered": lowered}


KERNEL = make_kernel(
    "ilkern.compute.compute_ir",
    category="compute",
    stage="middle",
    operations=("normalize_compute_ir", "annotate_address_spaces", "lower_simt", "build_resource_model", "bridge_compute_backend"),
    input_types=("il_module", "compute_ir", "kernel_metadata"),
    output_types=("compute_ir", "simt_ir", "resource_model", "backend_lowering"),
    description="Normalize ILKERN modules for compute/SIMT targets and bridge them to BEKERN compute backends.",
    metadata={
        "dependencies": [
            "domainlet.bekern.arch.spirv_compute",
            "domainlet.bekern.arch.directx_compute",
            "domainlet.bekern.arch.amdgpu_compute",
            "domainlet.bekern.arch.nvptx_compute",
        ],
        "targets": ["spirv", "directx", "amdgpu", "nvptx"],
    },
    executor=dispatched(
        {
            "normalize_compute_ir": _normalize_compute_ir,
            "annotate_address_spaces": _annotate_address_spaces,
            "lower_simt": _lower_simt,
            "build_resource_model": _build_resource_model,
            "bridge_compute_backend": _bridge_compute_backend,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
