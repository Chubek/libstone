"""ILKERN compute kernel: dispatch and launch geometry lowering."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.ilkern.compute._backend import normalize_module, run_backend, target_from_payload, vector3


def _normalize_launch_geometry(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = normalize_module(data, payload)
    compute = as_mapping(module.get("compute", {}))
    target = target_from_payload(payload, module)
    threads = vector3(payload.get("threads_per_group", compute.get("threads_per_group", [1, 1, 1])))
    groups = vector3(payload.get("groups", payload.get("grid", compute.get("groups", [1, 1, 1]))))
    wave_size = int(payload.get("wave_size", compute.get("wave_size", 32)))
    return {
        "target": target,
        "threads_per_group": threads,
        "groups": groups,
        "total_threads": threads[0] * threads[1] * threads[2] * groups[0] * groups[1] * groups[2],
        "wave_size": wave_size,
    }


def _estimate_occupancy(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    geometry = _normalize_launch_geometry(data, payload, options)
    threads_per_group = geometry["threads_per_group"][0] * geometry["threads_per_group"][1] * geometry["threads_per_group"][2]
    wave_size = int(geometry["wave_size"])
    waves_per_group = (threads_per_group + wave_size - 1) // wave_size
    max_waves = int(payload.get("max_waves_per_cu", payload.get("max_warps_per_sm", 64)))
    groups_per_unit = max(1, max_waves // max(1, waves_per_group))
    return {**geometry, "waves_per_group": waves_per_group, "groups_per_compute_unit": groups_per_unit}


def _lower_launch_geometry(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    occupancy = _estimate_occupancy(data, payload, options)
    result = run_backend(occupancy["target"], "launch", occupancy)
    return {**occupancy, "backend": result}


KERNEL = make_kernel(
    "ilkern.compute.launch_geometry",
    category="compute",
    stage="backend-bridge",
    operations=("normalize_launch_geometry", "estimate_occupancy", "lower_launch_geometry"),
    input_types=("compute_ir", "launch_config"),
    output_types=("launch_geometry", "occupancy_model", "backend_result"),
    description="Normalize compute dispatch geometry and lower it to backend launch constructs.",
    metadata={"targets": ["spirv", "directx", "amdgpu", "nvptx"]},
    executor=dispatched(
        {
            "normalize_launch_geometry": _normalize_launch_geometry,
            "estimate_occupancy": _estimate_occupancy,
            "lower_launch_geometry": _lower_launch_geometry,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
