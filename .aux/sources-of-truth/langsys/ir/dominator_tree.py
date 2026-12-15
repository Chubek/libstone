"""IR kernel: dominator tree analysis."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.dominator_tree",
    category="ir",
    stage="analysis",
    operations=("compute_dominators", "compute_frontiers"),
    input_types=("cfg",),
    output_types=("dom_tree", "frontiers"),
    description="Compute dominator tree and dominance frontiers.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
