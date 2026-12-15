"""Polyhedral kernel: iteration-domain normalization and summaries."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    make_isl_kernel,
    maybe_gist_set,
    parse_optional_union_set,
    parse_union_set,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    domain = parse_union_set(payload.get("domain"), key="domain")
    context = parse_optional_union_set(payload, "context")
    normalized = maybe_gist_set(domain.coalesce(), context)
    return {
        "domain": str(normalized),
        "params": str(normalized.params()),
        "lexmin": str(normalized.lexmin()),
        "lexmax": str(normalized.lexmax()),
        "is_empty": normalized.is_empty(),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.iteration_domain",
    operations=("normalize_domain", "summarize_domain"),
    input_types=("isl_union_set",),
    output_types=("polyhedral_domain_summary",),
    description="Normalize an ISL iteration domain and compute lexical bounds.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
