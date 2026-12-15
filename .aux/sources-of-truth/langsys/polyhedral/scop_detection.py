"""Detect and summarize static-control regions (SCoPs)."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    make_isl_kernel,
    parse_optional_union_set,
    parse_union_maps,
    parse_union_set,
    union_maps,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    domain = parse_union_set(payload.get("domain"), key="domain").coalesce()
    context = parse_optional_union_set(payload, "context")
    accesses = union_maps(parse_union_maps(payload, "accesses"))
    reasons: list[str] = []
    if domain.is_empty():
        reasons.append("empty-iteration-domain")
    if accesses is None:
        reasons.append("missing-memory-accesses")
    elif accesses.domain().intersect(domain).is_empty():
        reasons.append("accesses-do-not-intersect-domain")
    if context is not None and domain.gist_params(context.params()).is_empty():
        reasons.append("domain-inconsistent-with-context")
    valid = not reasons
    return {
        "is_scop": valid,
        "domain": str(domain),
        "statements": str(domain),
        "parameters": str(domain.params()),
        "accesses": str(accesses.coalesce()) if accesses is not None else "{}",
        "reasons": reasons,
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.scop_detection",
    operations=("detect_scop", "validate_scop"),
    input_types=("isl_union_set", "isl_union_map"),
    output_types=("polyhedral_scop_report",),
    description="Validate and summarize a Polly static-control part (SCoP).",
    handler=_run,
    metadata={"backend_family": "polly", "interop": {"format": "isl"}},
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
