"""IR kernel: loop nest analysis."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.loop_nest",
    category="ir",
    stage="analysis",
    operations=("discover_loops", "nest_loops"),
    input_types=("cfg",),
    output_types=("loop_forest",),
    description="Discover natural loops and nested loop structure.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
