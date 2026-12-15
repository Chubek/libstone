"""Polyhedral kernel: dependence legality under a scattering schedule."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import make_isl_kernel, parse_union_map


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    schedule = parse_union_map(payload.get("schedule"), key="schedule")
    dependences = parse_union_map(payload.get("dependences"), key="dependences")
    lex_forward = schedule.lex_lt_union_map(schedule).coalesce()
    non_forward = dependences.subtract(lex_forward).coalesce()
    return {
        "schedule": str(schedule.coalesce()),
        "dependences": str(dependences.coalesce()),
        "legal_dependences": str(dependences.intersect(lex_forward).coalesce()),
        "violations": str(non_forward),
        "is_legal": non_forward.is_empty(),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.schedule_legality",
    operations=("check_schedule_legality",),
    input_types=("isl_union_map",),
    output_types=("polyhedral_legality_report",),
    description="Check that dependences are lexicographically forward in a schedule.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
