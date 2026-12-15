"""Optimization kernel: common subexpression elimination."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.common_subexpression_elimination",
    category="optimization",
    stage="transform",
    operations=("find_common_subexpressions", "reuse_values"),
    input_types=("ir",),
    output_types=("ir",),
    description="Reuse repeated computations within a dominance region.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
