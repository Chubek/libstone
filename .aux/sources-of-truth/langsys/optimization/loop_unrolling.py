"""Optimization kernel: loop unrolling."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.loop_unrolling",
    category="optimization",
    stage="transform",
    operations=("unroll_loops", "replicate_bodies"),
    input_types=("ssa_cfg", "loop_info"),
    output_types=("ssa_cfg",),
    description="Replicate loop bodies to reduce control overhead.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
