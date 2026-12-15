"""Optimization kernel: scalar replacement of aggregates."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.scalar_replacement_of_aggregates",
    category="optimization",
    stage="transform",
    operations=("split_aggregates", "promote_fields"),
    input_types=("ir", "layout_info"),
    output_types=("ir",),
    description="Break aggregates into scalar pieces for faster SSA.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
