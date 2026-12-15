"""Polyhedral kernel: apply an explicit tiling map to a schedule range."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import make_isl_kernel, parse_union_map


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    schedule = parse_union_map(payload.get("schedule"), key="schedule")
    tile_map = parse_union_map(payload.get("tile_map"), key="tile_map")
    tiled = schedule.apply_range(tile_map).coalesce()
    return {
        "schedule": str(schedule.coalesce()),
        "tile_map": str(tile_map.coalesce()),
        "tiled_schedule": str(tiled),
        "tiled_range": str(tiled.range()),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.tile_schedule",
    operations=("tile_schedule",),
    input_types=("isl_union_map",),
    output_types=("polyhedral_schedule",),
    description="Apply an ISL range transformation that tiles schedule coordinates.",
    handler=_run,
    stage="transform",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
