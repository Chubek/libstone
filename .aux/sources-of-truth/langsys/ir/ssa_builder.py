"""IR kernel: SSA builder."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.ssa_builder",
    category="ir",
    stage="lowering",
    operations=("build_ssa", "insert_phi"),
    input_types=("cfg", "definitions"),
    output_types=("ssa_cfg",),
    description="Convert CFG form to SSA with explicit phi nodes.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
