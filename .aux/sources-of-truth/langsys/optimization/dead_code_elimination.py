"""Optimization kernel: dead code elimination."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.dead_code_elimination",
    category="optimization",
    stage="transform",
    operations=("eliminate_dead_code", "prune_unreachable"),
    input_types=("ir", "cfg"),
    output_types=("ir", "diagnostics"),
    description="Remove instructions and blocks with no observable effect.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
