"""ILKERN compute kernel: explicit relay to BEKERN compute backends."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import dispatched
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.compute._backend import (
    backend_kernel,
    backend_operation,
    backend_spec,
    flattened_instructions,
    list_backend_specs,
    normalize_module,
    target_from_payload,
)


def _list_compute_backends(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"backends": list_backend_specs()}


def _probe_compute_backend(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    target = target_from_payload(payload, module)
    kernel = backend_kernel(target)
    return {
        "target": target,
        "backend": backend_spec(target),
        "operations": list(kernel.operations),
        "advertisement": kernel.advertisement,
    }


def _dispatch_compute_backend(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    target = target_from_payload(payload, module)
    kind = str(payload.get("backend_kind", options.get("backend_kind", "lower")))
    operation = str(payload.get("backend_operation", options.get("backend_operation", backend_operation(target, kind))))
    backend_payload = {
        "target": target,
        "module": module,
        "instructions": flattened_instructions(module),
    }
    backend_payload.update({key: value for key, value in payload.items() if key not in {"data", "backend_kind", "backend_operation"}})
    result = backend_kernel(target).run(backend_payload, operation=operation)["result"]
    return {"target": target, "operation": operation, "backend": result}


KERNEL = make_kernel(
    "ilkern.compute.backend_relay",
    category="compute",
    stage="backend-bridge",
    operations=("list_compute_backends", "probe_compute_backend", "dispatch_compute_backend"),
    input_types=("il_module", "compute_ir", "backend_request"),
    output_types=("backend_descriptor", "backend_result"),
    description="Relay ILKERN compute payloads to SPIR-V, DirectX, AMDGPU, or NVPTX BEKERN backends.",
    metadata={"targets": ["spirv", "directx", "amdgpu", "nvptx"]},
    executor=dispatched(
        {
            "list_compute_backends": _list_compute_backends,
            "probe_compute_backend": _probe_compute_backend,
            "dispatch_compute_backend": _dispatch_compute_backend,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
