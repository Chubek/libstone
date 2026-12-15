"""Analyze parallel and vectorizable dimensions in an ISL schedule."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import make_isl_kernel
from domainlet.langsys.polyhedral._pollykit import (
    schedule_for_payload,
    schedule_tree_summary,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    _domain, schedule = schedule_for_payload(payload)
    bands = schedule_tree_summary(schedule)
    dimensions: list[dict[str, Any]] = []
    offset = 0
    for band in bands:
        for index, coincident in enumerate(band["coincident"]):
            dimensions.append(
                {
                    "dimension": offset + index,
                    "band_depth": band["depth"],
                    "member": index,
                    "coincident": coincident,
                    "parallel": coincident,
                    "vectorizable": coincident,
                }
            )
        offset += band["members"]
    return {
        "schedule": str(schedule.get_map().coalesce()),
        "bands": bands,
        "dimensions": dimensions,
        "parallel_dimensions": [
            item["dimension"] for item in dimensions if item["parallel"]
        ],
        "vector_dimensions": [
            item["dimension"] for item in dimensions if item["vectorizable"]
        ],
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.parallelism",
    operations=("analyze_parallelism", "find_parallel_dimensions", "mark_vectorizable"),
    input_types=("isl_union_set", "isl_union_map"),
    output_types=("polyhedral_parallelism_report",),
    description=(
        "Expose Polly schedule-band coincidence information as parallel and "
        "vectorization candidates."
    ),
    handler=_run,
    stage="analysis",
    metadata={"backend_family": "polly", "interop": {"format": "isl"}},
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
