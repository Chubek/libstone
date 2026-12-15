"""Polyhedral kernel: split access footprints by explicit storage partitions."""

from __future__ import annotations

from collections.abc import Mapping
from typing import Any

from domainlet.langsys.polyhedral._islkit import (
    PolyhedralError,
    make_isl_kernel,
    parse_union_maps,
    parse_union_set,
    union_maps,
)


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    accesses = union_maps(parse_union_maps(payload, "accesses"))
    if accesses is None:
        raise PolyhedralError("accesses must contain at least one access map")
    footprint = accesses.range().coalesce()
    raw_partitions = payload.get("partitions", {})
    if not isinstance(raw_partitions, Mapping):
        raise PolyhedralError("partitions must map names to ISL union set strings")

    partitions: dict[str, str] = {}
    covered = None
    for name, spec in raw_partitions.items():
        partition = parse_union_set(spec, key=f"partitions.{name}")
        covered = partition if covered is None else covered.union(partition)
        partitions[str(name)] = str(footprint.intersect(partition).coalesce())

    unpartitioned = footprint
    if covered is not None:
        unpartitioned = footprint.subtract(covered.coalesce()).coalesce()

    return {
        "accesses": str(accesses.coalesce()),
        "footprint": str(footprint),
        "partitions": partitions,
        "unpartitioned": str(unpartitioned),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.array_partition",
    operations=("partition_footprint",),
    input_types=("isl_union_map", "isl_union_set"),
    output_types=("polyhedral_partition_report",),
    description="Intersect access footprints with named storage partitions.",
    handler=_run,
    stage="transform",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
