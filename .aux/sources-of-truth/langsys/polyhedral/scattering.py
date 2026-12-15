"""Polyhedral kernel: statement scattering and inverse lookup maps."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    make_isl_kernel,
    parse_optional_union_map,
    parse_union_map,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    schedule = parse_union_map(payload.get("schedule"), key="schedule")
    relation = parse_optional_union_map(payload, "relation")
    scattered = relation.apply_range(schedule) if relation is not None else schedule
    scattered = scattered.coalesce()
    return {
        "scattering": str(scattered),
        "domain": str(scattered.domain()),
        "timepoints": str(scattered.range()),
        "inverse": str(scattered.reverse().coalesce()),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.scattering",
    operations=("scatter_relation", "invert_scattering"),
    input_types=("isl_union_map",),
    output_types=("polyhedral_scattering_map",),
    description="Apply schedules as scattering maps and expose inverse lookup relations.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
