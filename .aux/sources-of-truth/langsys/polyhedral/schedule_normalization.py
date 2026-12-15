"""Polyhedral kernel: schedule map normalization."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    make_isl_kernel,
    maybe_gist_map,
    parse_optional_union_set,
    parse_union_map,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    schedule = parse_union_map(payload.get("schedule"), key="schedule")
    context = parse_optional_union_set(payload, "context")
    normalized = maybe_gist_map(schedule.coalesce(), context)
    return {
        "schedule": str(normalized),
        "domain": str(normalized.domain()),
        "range": str(normalized.range()),
        "reverse": str(normalized.reverse().coalesce()),
        "is_empty": normalized.is_empty(),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.schedule_normalization",
    operations=("normalize_schedule", "summarize_schedule"),
    input_types=("isl_union_map",),
    output_types=("polyhedral_schedule_summary",),
    description="Coalesce and summarize ISL scattering schedule maps.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
