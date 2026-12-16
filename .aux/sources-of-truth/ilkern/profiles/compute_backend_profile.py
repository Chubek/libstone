"""ILKERN profile kernel: compute backend specialization profile."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.compute._backend import (
    backend_spec,
    list_backend_specs,
    normalize_module,
    target_from_payload,
)


def _apply_compute_backend_profile(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    spec = backend_spec(target_from_payload(payload, module))
    compute = as_mapping(module.get("compute", {}))
    compute.update(
        {
            "target": spec["name"],
            "backend_module": spec["module"],
            "artifact": spec["artifact"],
            "resource_model": spec["resource_model"],
        }
    )
    module["profile"] = "compute-backend"
    module["compute"] = compute
    module.setdefault("dialects", [])
    if "compute" not in module["dialects"]:
        module["dialects"].append("compute")
    return {"module": module, "backend": spec}


def _select_backend_kernel(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    target = target_from_payload(payload, module)
    return {"backend": backend_spec(target)}


def _describe_compute_backend(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "compute-backend", "backends": list_backend_specs()}


KERNEL = make_kernel(
    "ilkern.profiles.compute_backend_profile",
    category="profile",
    stage="specialization",
    operations=("apply_compute_backend_profile", "select_backend_kernel", "describe_compute_backend"),
    input_types=("il_module", "compute_ir", "kernel_metadata"),
    output_types=("compute_profile", "backend_descriptor"),
    description="Specialize ILKERN modules for SPIR-V, DirectX, AMDGPU, and NVPTX compute backends.",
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
            "apply_compute_backend_profile": _apply_compute_backend_profile,
            "select_backend_kernel": _select_backend_kernel,
            "describe_compute_backend": _describe_compute_backend,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
