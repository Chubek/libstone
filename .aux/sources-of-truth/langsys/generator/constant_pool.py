"""Constant-pool construction: intern strings and numeric constants, deduplicate, assign section labels, and emit read-only data."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.generator.constant_pool",
    category="generator",
    stage="middle",
    operations=('intern_constants', 'assign_labels', 'emit_data_section', 'deduplicate'),
    input_types=('ast_constants',),
    output_types=('constant_pool', 'label_map'),
    description="Constant-pool construction: intern strings and numeric constants, deduplicate, assign section labels, and emit read-only data.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
