"""Optimization kernel: sparse conditional constant propagation."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.sparse_conditional_constant_propagation",
    category="optimization",
    stage="transform",
    operations=("propagate_constants", "prune_feasible_edges"),
    input_types=("ssa_cfg",),
    output_types=("ssa_cfg", "diagnostics"),
    description="Propagate constants and eliminate infeasible control flow.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
