"""Optimization kernel: constant folding."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.constant_folding",
    category="optimization",
    stage="transform",
    operations=("fold_constants", "propagate_literals"),
    input_types=("ir",),
    output_types=("ir", "diagnostics"),
    description="Replace constant expressions with literal values.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
