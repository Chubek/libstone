"""Polly-compatible polyhedral scheduling kernel."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import make_isl_kernel
from domainlet.langsys.polyhedral._pollykit import (
    polly_backend_status,
    schedule_for_payload,
    schedule_tree_summary,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    domain, schedule = schedule_for_payload(payload)
    schedule_map = schedule.get_map().coalesce()
    bands = schedule_tree_summary(schedule)
    return {
        "domain": str(domain.coalesce()),
        "schedule": str(schedule_map),
        "schedule_tree": str(schedule),
        "bands": bands,
        "band_count": len(bands),
        "backend": polly_backend_status(),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.schedule",
    operations=("compute_schedule", "schedule_polyhedral_scop", "summarize_schedule_tree"),
    input_types=("isl_union_set", "isl_union_map"),
    output_types=("polyhedral_schedule", "polly_schedule_tree"),
    description=(
        "Compute a dependence-valid ISL schedule and expose its schedule tree "
        "for LLVM Polly-compatible consumers."
    ),
    handler=_run,
    stage="transform",
    metadata={
        "backend_family": "polly",
        "interop": {"format": "isl", "objects": ["union_set", "union_map", "schedule"]},
        "operations": ["schedule", "tiling", "fusion", "interchange", "parallelism"],
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
