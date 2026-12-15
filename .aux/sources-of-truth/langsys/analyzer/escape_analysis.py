"""Escape analysis: determine which allocations never escape their creating function, enabling stack allocation or scalar replacement."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.analyzer.escape_analysis",
    category="analyzer",
    stage="middle",
    operations=('track_capture', 'decide_stack_alloc', 'decide_heap_alloc', 'propagate_noescape'),
    input_types=('ir_function', 'call_graph'),
    output_types=('escape_info',),
    description="Escape analysis: determine which allocations never escape their creating function, enabling stack allocation or scalar replacement.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
