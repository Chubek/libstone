"""Helpers for Polly-compatible polyhedral kernels.

LLVM Polly exchanges its core objects as ISL sets, maps, and schedule trees.
This module keeps that boundary optional: ``islpy`` is the required execution
backend, while a Python package named ``polly`` is only probed for diagnostics.
"""

from __future__ import annotations

from collections.abc import Mapping, Sequence
import importlib
import importlib.metadata
from typing import Any

import islpy as isl

from domainlet.langsys.polyhedral._islkit import (
    PolyhedralError,
    parse_optional_union_map,
    parse_union_map,
    parse_union_set,
)


def empty_relation(domain: isl.UnionSet) -> isl.UnionMap:
    """Return an empty statement-to-statement relation for ``domain``."""
    return isl.UnionMap.empty(domain.get_space().map_from_set())


def relation_from_payload(
    payload: Mapping[str, Any],
    domain: isl.UnionSet,
    key: str = "validity",
) -> isl.UnionMap:
    """Read a relation, falling back to a second key or an empty relation."""
    relation = parse_optional_union_map(payload, key)
    if relation is not None:
        return relation.coalesce()
    if key != "dependences":
        relation = parse_optional_union_map(payload, "dependences")
        if relation is not None:
            return relation.coalesce()
    return empty_relation(domain)


def schedule_for_payload(payload: Mapping[str, Any]) -> tuple[isl.UnionSet, isl.Schedule]:
    """Compute a deterministic ISL schedule from Polly-style payload fields."""
    domain = parse_union_set(payload.get("domain"), key="domain")
    validity = relation_from_payload(payload, domain, "validity")
    proximity = parse_optional_union_map(payload, "proximity")
    if proximity is None:
        proximity = validity
    try:
        return domain, domain.compute_schedule(validity, proximity)
    except Exception as exc:
        raise PolyhedralError(f"unable to compute schedule: {exc}") from exc


def schedule_tree_summary(schedule: isl.Schedule) -> list[dict[str, Any]]:
    """Flatten schedule bands into serializable Polly-style metadata."""
    bands: list[dict[str, Any]] = []

    def visit(node: isl.ScheduleNode, depth: int) -> None:
        node_type = str(node.get_type()).rsplit(".", 1)[-1]
        if node_type == "band":
            members = node.band_n_member()
            bands.append(
                {
                    "depth": depth,
                    "members": members,
                    "partial_schedule": str(
                        node.band_get_partial_schedule_union_map().coalesce()
                    ),
                    "permutable": bool(node.band_get_permutable()),
                    "coincident": [
                        bool(node.band_member_get_coincident(index))
                        for index in range(members)
                    ],
                }
            )
        for index in range(node.n_children()):
            visit(node.child(index), depth + 1)

    visit(schedule.get_root(), 0)
    return bands


def polly_backend_status() -> dict[str, Any]:
    """Describe optional Polly bindings without making them an import dependency."""
    status: dict[str, Any] = {
        "islpy": True,
        "islpy_version": getattr(isl, "__version__", "unknown"),
        "python_polly": False,
        "python_polly_version": None,
        "python_polly_importable": False,
        "python_polly_error": None,
    }
    try:
        distribution = importlib.metadata.distribution("polly")
        status["python_polly"] = True
        status["python_polly_version"] = distribution.version
    except importlib.metadata.PackageNotFoundError:
        return status
    except Exception as exc:
        status["python_polly_error"] = str(exc)

    try:
        module = importlib.import_module("polly")
        summary = str(distribution.metadata.get("Summary", "")).lower()
        # The published ``polly`` package is a hreflang checker, not LLVM
        # Polly's bindings. Do not report it as a usable optimization backend.
        is_llvm_polly = any(
            hasattr(module, attribute)
            for attribute in ("ScopInfo", "Schedule", "isl", "optimize")
        ) and "hreflang" not in summary
        status["python_polly_importable"] = is_llvm_polly
        if not is_llvm_polly:
            status["python_polly_error"] = (
                "installed 'polly' distribution is not LLVM Polly Python bindings"
            )
    except Exception as exc:
        status["python_polly_error"] = f"{type(exc).__name__}: {exc}"
    return status


def require_sequence(value: Any, key: str) -> Sequence[Any]:
    if isinstance(value, (str, bytes)) or not isinstance(value, Sequence):
        raise PolyhedralError(f"{key} must be a sequence")
    return value
