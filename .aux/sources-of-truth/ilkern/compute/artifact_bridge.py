"""ILKERN compute kernel: backend artifact and object-format bridge."""

from __future__ import annotations

from importlib import import_module
from typing import Any, Mapping

from domainlet.ilkern._common import as_list, dispatched
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.compute._backend import backend_spec, flattened_instructions, normalize_module, run_backend, target_from_payload


def _select_binformat_backend(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    spec = backend_spec(target_from_payload(payload, module))
    return {"target": spec["name"], "binformat": spec["binformat"], "artifact": spec["artifact"]}


def _plan_compute_artifact(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    selected = _select_binformat_backend(data, payload, options)
    sections = as_list(payload.get("sections", [".text", ".rodata"]))
    return {
        **selected,
        "sections": [{"name": str(item), "kind": "code" if str(item) == ".text" else "data"} for item in sections],
        "entry": str(payload.get("entry", "main")),
    }


def _lower_compute_artifact(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    plan = _plan_compute_artifact(module, payload, options)
    lowered = run_backend(plan["target"], "lower", {"module": module, "instructions": flattened_instructions(module), "target": plan["target"]})
    binformat_kernel = import_module(plan["binformat"]).KERNEL
    section_result = binformat_kernel.run({"sections": plan["sections"]}, operation="plan_sections")["result"]
    return {**plan, "backend": lowered, "binformat": section_result}


KERNEL = make_kernel(
    "ilkern.compute.artifact_bridge",
    category="compute",
    stage="backend-bridge",
    operations=("select_binformat_backend", "plan_compute_artifact", "lower_compute_artifact"),
    input_types=("compute_ir", "il_module", "object_plan"),
    output_types=("artifact_plan", "backend_result", "binformat_plan"),
    description="Bridge lowered compute kernels into target artifact and object-format planning backends.",
    metadata={
        "dependencies": [
            "domainlet.bekern.arch.spirv_binformat",
            "domainlet.bekern.arch.directx_binformat",
            "domainlet.bekern.arch.amdgpu_binformat",
            "domainlet.bekern.arch.nvptx_binformat",
        ],
        "targets": ["spirv", "directx", "amdgpu", "nvptx"],
    },
    executor=dispatched(
        {
            "select_binformat_backend": _select_binformat_backend,
            "plan_compute_artifact": _plan_compute_artifact,
            "lower_compute_artifact": _lower_compute_artifact,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
