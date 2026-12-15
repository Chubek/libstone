"""Polyhedral kernel: transitive closure of dependence relations."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import make_isl_kernel, parse_union_map


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    dependences = parse_union_map(payload.get("dependences"), key="dependences")
    closure, exact = dependences.transitive_closure()
    closure = closure.coalesce()
    return {
        "dependences": str(dependences.coalesce()),
        "closure": str(closure),
        "exact": bool(exact),
        "has_cycles": not closure.intersect(dependences.reverse()).is_empty(),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.dependence_closure",
    operations=("close_dependences", "detect_dependence_cycles"),
    input_types=("isl_union_map",),
    output_types=("polyhedral_dependence_closure",),
    description="Compute transitive dependence closure and report possible cycles.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
