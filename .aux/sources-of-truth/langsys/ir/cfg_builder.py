"""IR kernel: CFG builder."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.cfg_builder",
    category="ir",
    stage="lowering",
    operations=("build_cfg", "split_blocks"),
    input_types=("ast", "control_flow"),
    output_types=("cfg",),
    description="Build a control-flow graph from structured syntax.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
