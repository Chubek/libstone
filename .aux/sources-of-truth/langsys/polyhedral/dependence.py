"""Polyhedral kernel: memory dependence construction from access maps."""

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


def _compose_sources_to_sinks(source, sink):
    return source.apply_range(sink.reverse()).coalesce()


def _run(payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Mapping[str, Any]:
    domain = parse_optional_union_set(payload, "domain")
    reads = union_maps(parse_union_maps(payload, "reads"))
    writes = union_maps(parse_union_maps(payload, "writes"))

    if reads is not None:
        reads = maybe_restrict_domain(reads, domain)
    if writes is not None:
        writes = maybe_restrict_domain(writes, domain)

    flow = _compose_sources_to_sinks(writes, reads) if writes is not None and reads is not None else None
    anti = _compose_sources_to_sinks(reads, writes) if reads is not None and writes is not None else None
    output = _compose_sources_to_sinks(writes, writes) if writes is not None else None
    all_deps = union_maps([item for item in (flow, anti, output) if item is not None])

    return {
        "reads": str(reads) if reads is not None else "{}",
        "writes": str(writes) if writes is not None else "{}",
        "flow": str(flow) if flow is not None else "{}",
        "anti": str(anti) if anti is not None else "{}",
        "output": str(output) if output is not None else "{}",
        "dependences": str(all_deps) if all_deps is not None else "{}",
        "has_dependences": bool(all_deps is not None and not all_deps.is_empty()),
    }


KERNEL = make_isl_kernel(
    "langsys.polyhedral.dependence",
    operations=("build_memory_dependences", "summarize_dependences"),
    input_types=("isl_union_map", "isl_union_set"),
    output_types=("polyhedral_dependence_graph",),
    description="Compose read/write access maps into flow, anti, and output dependences.",
    handler=_run,
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
