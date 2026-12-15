"""Generate a textual ISL AST from a Polly-compatible schedule."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

import islpy as isl

from domainlet.langsys.polyhedral._islkit import (
    PolyhedralError,
    make_isl_kernel,
    parse_optional_union_set,
)
from domainlet.langsys.polyhedral._pollykit import schedule_for_payload


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    domain, computed = schedule_for_payload(payload)
    context = parse_optional_union_set(payload, "context")
    if context is None:
        context = domain.params()
    else:
        context = context.params()
    try:
        build = isl.AstBuild.from_context(context)
        # ``Schedule.get_map()`` omits iteration constraints; retain them so
        # ISL can derive bounded loop limits for AST generation.
        schedule_map = computed.get_map().intersect_domain(domain)
        ast = build.ast_from_schedule(schedule_map)
    except Exception as exc:
        raise PolyhedralError(f"unable to generate ISL AST: {exc}") from exc
    return {
        "domain": str(domain),
        "schedule": str(schedule_map.coalesce()),
        "ast": str(ast),
        "backend": "islpy",
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.ast_generation",
    operations=("generate_ast", "emit_loop_nest"),
    input_types=("isl_union_set", "isl_union_map"),
    output_types=("polyhedral_ast",),
    description="Lower a Polly schedule map to an ISL loop AST representation.",
    handler=_run,
    stage="lowering",
    metadata={"backend_family": "polly", "interop": {"format": "isl"}},
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
