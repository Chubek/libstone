"""Scalar replacement of aggregates: decompose struct/array allocations into individual scalar variables for better register allocation."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.transformer.scalar_replacement",
    category="transformer",
    stage="middle",
    operations=('find_aggregate_alloca', 'split_into_scalars', 'rewrite_accesses', 'dead_aggregate_removal'),
    input_types=('ir_function', 'alias_info'),
    output_types=('ir_function',),
    description="Scalar replacement of aggregates: decompose struct/array allocations into individual scalar variables for better register allocation.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
