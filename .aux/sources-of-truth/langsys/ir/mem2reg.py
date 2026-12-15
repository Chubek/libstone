"""IR kernel: mem2reg promotion."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.mem2reg",
    category="ir",
    stage="lowering",
    operations=("promote_memory", "scalarize_slots"),
    input_types=("cfg", "memory"),
    output_types=("ssa_cfg",),
    description="Promote stack slots into SSA registers.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
