"""Optimization kernel: global value numbering."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.global_value_numbering",
    category="optimization",
    stage="transform",
    operations=("number_values", "merge_equivalences"),
    input_types=("ir", "cfg"),
    output_types=("ir", "value_table"),
    description="Canonicalize equivalent expressions across the function.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
