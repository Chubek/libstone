"""Shared routing helpers for ILKERN compute backend bridge kernels."""

from __future__ import annotations

from importlib import import_module
from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, ensure_module


BACKEND_SPECS: dict[str, dict[str, Any]] = {
    "spirv": {
        "name": "spirv",
        "display": "SPIR-V",
        "module": "domainlet.bekern.arch.spirv_compute",
        "binformat": "domainlet.bekern.arch.spirv_binformat",
        "aliases": ("spv", "vulkan", "opencl"),
        "artifact": "spirv_module",
        "resource_model": "descriptor_sets",
        "operations": {
            "lower": "lower_spirv",
            "launch": "lower_workgroup",
            "memory": "lower_workgroup",
            "barrier": "lower_subgroup",
            "resources": "manage_descriptor_sets",
        },
    },
    "directx": {
        "name": "directx",
        "display": "DirectX",
        "module": "domainlet.bekern.arch.directx_compute",
        "binformat": "domainlet.bekern.arch.directx_binformat",
        "aliases": ("dxil", "dxbc", "hlsl", "d3d"),
        "artifact": "dxil_module",
        "resource_model": "register_spaces",
        "operations": {
            "lower": "lower_dxil",
            "launch": "lower_wave_ops",
            "memory": "lower_resource_ops",
            "barrier": "lower_wave_ops",
            "resources": "manage_resource_bindings",
        },
    },
    "amdgpu": {
        "name": "amdgpu",
        "display": "AMDGPU",
        "module": "domainlet.bekern.arch.amdgpu_compute",
        "binformat": "domainlet.bekern.arch.amdgpu_binformat",
        "aliases": ("gcn", "rocm", "hip"),
        "artifact": "amdgpu_code_object",
        "resource_model": "kernarg_and_descriptors",
        "operations": {
            "lower": "lower_amdgpu",
            "launch": "manage_wavefronts",
            "memory": "lower_memory_space",
            "barrier": "manage_wavefronts",
            "resources": "lower_memory_space",
        },
    },
    "nvptx": {
        "name": "nvptx",
        "display": "NVPTX",
        "module": "domainlet.bekern.arch.nvptx_compute",
        "binformat": "domainlet.bekern.arch.nvptx_binformat",
        "aliases": ("ptx", "cuda", "nvidia"),
        "artifact": "nvptx_mir",
        "resource_model": "param_and_global",
        "operations": {
            "lower": "lower_nvptx",
            "launch": "manage_thread_blocks",
            "memory": "lower_global_memory",
            "barrier": "lower_lane_ops",
            "resources": "lower_global_memory",
        },
    },
}

_ALIASES = {
    alias: name
    for name, spec in BACKEND_SPECS.items()
    for alias in (name, *spec["aliases"])
}


def normalize_target(value: Any) -> str:
    """Return the canonical compute backend key for a target-like value."""
    key = str(value or "spirv").lower().replace("-", "").replace("_", "")
    return _ALIASES.get(key, key)


def target_from_payload(payload: Mapping[str, Any], module: Mapping[str, Any] | None = None) -> str:
    module = module or {}
    compute = as_mapping(module.get("compute", {}))
    return normalize_target(
        payload.get(
            "target",
            payload.get(
                "backend",
                compute.get("target", module.get("target", module.get("backend", "spirv"))),
            ),
        )
    )


def backend_spec(target: Any) -> dict[str, Any]:
    name = normalize_target(target)
    if name not in BACKEND_SPECS:
        raise ValueError(f"unsupported compute backend: {target!r}")
    spec = dict(BACKEND_SPECS[name])
    spec["aliases"] = list(spec["aliases"])
    spec["operations"] = dict(spec["operations"])
    return spec


def list_backend_specs() -> list[dict[str, Any]]:
    return [backend_spec(name) for name in sorted(BACKEND_SPECS)]


def backend_kernel(target: Any):
    return import_module(backend_spec(target)["module"]).KERNEL


def backend_operation(target: Any, kind: str) -> str:
    spec = backend_spec(target)
    return str(spec["operations"].get(kind, spec["operations"]["lower"]))


def run_backend(target: Any, kind: str, payload: Mapping[str, Any]) -> dict[str, Any]:
    operation = backend_operation(target, kind)
    return backend_kernel(target).run(dict(payload), operation=operation)["result"]


def normalize_module(data: Any, payload: Mapping[str, Any]) -> dict[str, Any]:
    module = ensure_module(data)
    target = target_from_payload(payload, module)
    compute = as_mapping(module.get("compute", {}))
    compute.setdefault("target", target)
    compute.setdefault("execution", "simt")
    module["compute"] = compute
    module["target"] = target
    return module


def flattened_instructions(module: Mapping[str, Any]) -> list[dict[str, Any]]:
    instructions: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            instructions.extend(as_mapping(item) for item in as_list(block.get("instructions", [])))
    return instructions


def vector3(value: Any, default: tuple[int, int, int] = (1, 1, 1)) -> list[int]:
    values = as_list(value)
    padded = (values + list(default))[:3]
    return [max(1, int(item)) for item in padded]
