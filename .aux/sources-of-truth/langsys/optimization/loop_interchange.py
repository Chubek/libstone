"""Optimization kernel: loop interchange."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.loop_interchange",
    category="optimization",
    stage="transform",
    operations=("interchange_loops", "reshape_iteration_space"),
    input_types=("ssa_cfg", "loop_nest"),
    output_types=("ssa_cfg",),
    description="Swap nested loops to improve locality and vectorization.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
