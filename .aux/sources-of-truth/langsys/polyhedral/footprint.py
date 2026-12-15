"""Polyhedral kernel: memory footprint aggregation."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    make_isl_kernel,
    maybe_restrict_domain,
    parse_optional_union_set,
    parse_union_maps,
    union_maps,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    domain = parse_optional_union_set(payload, "domain")
    accesses = union_maps(parse_union_maps(payload, "accesses"))
    if accesses is None:
        return {"accesses": "{}", "footprint": "{}", "is_empty": True}
    restricted = maybe_restrict_domain(accesses.coalesce(), domain)
    footprint = restricted.range().coalesce()
    return {
        "accesses": str(restricted),
        "statements": str(restricted.domain()),
        "footprint": str(footprint),
        "params": str(footprint.params()),
        "is_empty": footprint.is_empty(),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.footprint",
    operations=("compute_footprint", "summarize_footprint"),
    input_types=("isl_union_map", "isl_union_set"),
    output_types=("polyhedral_memory_footprint",),
    description="Aggregate statement-to-storage access maps into memory footprints.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
