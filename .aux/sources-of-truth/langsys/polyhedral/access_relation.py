"""Polyhedral kernel: memory access relation normalization."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    make_isl_kernel,
    maybe_restrict_domain,
    parse_optional_union_set,
    parse_union_map,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    access = parse_union_map(payload.get("access"), key="access")
    domain = parse_optional_union_set(payload, "domain")
    relation = maybe_restrict_domain(access.coalesce(), domain)
    return {
        "access": str(relation),
        "statements": str(relation.domain()),
        "footprint": str(relation.range().coalesce()),
        "inverse": str(relation.reverse().coalesce()),
        "is_empty": relation.is_empty(),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.access_relation",
    operations=("normalize_access", "summarize_access"),
    input_types=("isl_union_map", "isl_union_set"),
    output_types=("polyhedral_access_summary",),
    description="Normalize statement-to-storage access maps and summarize footprints.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
