"""Optimization kernel: strength reduction."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.strength_reduction",
    category="optimization",
    stage="transform",
    operations=("reduce_strength", "rewrite_inductions"),
    input_types=("ir", "loop_info"),
    output_types=("ir",),
    description="Rewrite expensive operations into cheaper equivalents.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
