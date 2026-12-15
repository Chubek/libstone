"""Optimization kernel: dead store elimination."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.dead_store_elimination",
    category="optimization",
    stage="transform",
    operations=("remove_dead_stores", "trim_memory_writes"),
    input_types=("ir", "alias_info"),
    output_types=("ir",),
    description="Drop stores that are overwritten before being read.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
