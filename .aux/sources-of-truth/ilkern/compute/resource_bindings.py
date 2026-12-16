"""ILKERN compute kernel: resource and descriptor binding lowering."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.compute._backend import backend_spec, normalize_module, run_backend, target_from_payload


def _raw_bindings(module: Mapping[str, Any], payload: Mapping[str, Any]) -> list[Any]:
    compute = as_mapping(module.get("compute", {}))
    return as_list(payload.get("bindings", payload.get("resources", compute.get("bindings", compute.get("resources", [])))))


def _normalize_resource_bindings(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    target = target_from_payload(payload, module)
    spec = backend_spec(target)
    bindings = []
    for index, raw in enumerate(_raw_bindings(module, payload)):
        item = as_mapping(raw)
        kind = str(item.get("kind", item.get("type", "buffer")))
        bindings.append(
            {
                "name": str(item.get("name", f"resource{index}")),
                "kind": kind,
                "space": int(item.get("space", item.get("set", 0))),
                "binding": int(item.get("binding", item.get("slot", index))),
                "access": str(item.get("access", "read_write")),
                "target": target,
                "model": spec["resource_model"],
            }
        )
    return {"target": target, "bindings": bindings, "count": len(bindings), "resource_model": spec["resource_model"]}


def _validate_resource_bindings(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    normalized = _normalize_resource_bindings(data, payload, options)
    seen: set[tuple[int, int]] = set()
    diagnostics = []
    for item in normalized["bindings"]:
        key = (int(item["space"]), int(item["binding"]))
        if key in seen:
            diagnostics.append({"severity": "error", "code": "duplicate-binding", "binding": list(key)})
        seen.add(key)
    return {**normalized, "valid": not diagnostics, "diagnostics": diagnostics}


def _lower_resource_bindings(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    normalized = _validate_resource_bindings(data, payload, options)
    result = run_backend(
        normalized["target"],
        "resources",
        {"target": normalized["target"], "resources": normalized["bindings"], "bindings": normalized["bindings"]},
    )
    return {**normalized, "backend": result}


KERNEL = make_kernel(
    "ilkern.compute.resource_bindings",
    category="compute",
    stage="backend-bridge",
    operations=("normalize_resource_bindings", "validate_resource_bindings", "lower_resource_bindings"),
    input_types=("compute_ir", "resource_table", "il_module"),
    output_types=("resource_bindings", "backend_result"),
    description="Normalize and lower compute resources through descriptor/register-space backends.",
    metadata={"targets": ["spirv", "directx", "amdgpu", "nvptx"]},
    executor=dispatched(
        {
            "normalize_resource_bindings": _normalize_resource_bindings,
            "validate_resource_bindings": _validate_resource_bindings,
            "lower_resource_bindings": _lower_resource_bindings,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
