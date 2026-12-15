"""Polyhedral kernel: parameter extraction and context simplification."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

import islpy as isl

from domainlet.langsys.polyhedral._islkit import (
    make_isl_kernel,
    parse_optional_union_set,
    parse_union_set,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    domain = parse_union_set(payload.get("domain"), key="domain")
    context = parse_optional_union_set(payload, "context")
    params = domain.params().coalesce()
    if context is not None:
        params = params.intersect(context.params()).coalesce()
        domain = domain.gist_params(params).coalesce()
    return {
        "domain": str(domain.coalesce()),
        "parameter_context": str(params),
        "parameter_count": params.dim(isl.dim_type.param),
        "has_parameters": params.dim(isl.dim_type.param) > 0,
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.parameter_context",
    operations=("extract_parameters", "gist_with_context"),
    input_types=("isl_union_set",),
    output_types=("polyhedral_parameter_context",),
    description="Extract and apply parameter constraints for a polyhedral domain.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
