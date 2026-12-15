"""Side-effect analysis: classify reads/writes/allocations per function, summarize inter-procedurally, and propagate pure/const attributes."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.analyzer.side_effect",
    category="analyzer",
    stage="middle",
    operations=('classify_effects', 'summarize_function', 'check_purity', 'propagate_effects'),
    input_types=('ir_function', 'call_graph'),
    output_types=('effect_summary',),
    description="Side-effect analysis: classify reads/writes/allocations per function, summarize inter-procedurally, and propagate pure/const attributes.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
