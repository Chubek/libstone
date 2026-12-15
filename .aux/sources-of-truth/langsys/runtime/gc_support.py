"""Tracing garbage-collector support: walk root set from stack maps, mark reachable objects, sweep dead allocations."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.runtime.gc_support",
    category="runtime",
    stage="middle",
    operations=('walk_roots', 'trace_heap', 'mark_reachable', 'sweep_unmarked'),
    input_types=('heap_graph', 'stack_maps'),
    output_types=('live_set', 'free_list'),
    description="Tracing garbage-collector support: walk root set from stack maps, mark reachable objects, sweep dead allocations.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
