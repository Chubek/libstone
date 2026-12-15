"""IR kernel: phi elimination."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.phi_elimination",
    category="ir",
    stage="lowering",
    operations=("eliminate_phi", "resolve_parallel_copy"),
    input_types=("ssa_cfg",),
    output_types=("cfg",),
    description="Remove phi nodes after SSA-based analysis.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
