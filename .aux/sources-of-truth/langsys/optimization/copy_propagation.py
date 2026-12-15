"""Optimization kernel: copy propagation."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.copy_propagation",
    category="optimization",
    stage="transform",
    operations=("propagate_copies", "collapse_moves"),
    input_types=("ir",),
    output_types=("ir",),
    description="Replace redundant copies with their source values.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
