"""Apply explicit Polly/ISL schedule transformations."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    PolyhedralError,
    make_isl_kernel,
    parse_union_map,
)
from domainlet.langsys.polyhedral._pollykit import schedule_for_payload


def _run(payload: Mapping[str, Any], options: Mapping[str, Any]) -> Mapping[str, Any]:
    _domain, computed = schedule_for_payload(payload)
    schedule = computed.get_map().coalesce()
    transform_value = payload.get("transform") or payload.get("tile_map")
    operation = str(options.get("operation", "apply_schedule_transform"))
    if transform_value not in (None, ""):
        transform = parse_union_map(transform_value, key="transform")
        transformed = schedule.apply_range(transform).coalesce()
    else:
        transformed = schedule
    if operation in {"interchange", "skew", "tile"} and transform_value in (None, ""):
        raise PolyhedralError(
            f"{operation} requires an explicit affine 'transform' or 'tile_map'"
        )
    return {
        "operation": operation,
        "input_schedule": str(schedule),
        "transform": str(transform) if transform_value not in (None, "") else "{}",
        "schedule": str(transformed),
        "changed": str(transformed) != str(schedule),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.schedule_transform",
    operations=(
        "apply_schedule_transform",
        "tile",
        "interchange",
        "skew",
        "fuse",
    ),
    input_types=("isl_union_set", "isl_union_map"),
    output_types=("polyhedral_schedule",),
    description=(
        "Apply caller-supplied affine transformations for Polly tiling, "
        "interchange, skewing, and fusion."
    ),
    handler=_run,
    stage="transform",
    metadata={"backend_family": "polly", "interop": {"format": "isl"}},
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
