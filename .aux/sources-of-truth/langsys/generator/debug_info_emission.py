"""DWARF debug information emission: emit line-number program, scope DIEs, type descriptions, and macro sections."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.generator.debug_info",
    category="generator",
    stage="middle",
    operations=('emit_dwarf_line', 'emit_scope_info', 'emit_type_die', 'emit_macro_info'),
    input_types=('ast', 'source_map'),
    output_types=('debug_info_section',),
    description="DWARF debug information emission: emit line-number program, scope DIEs, type descriptions, and macro sections.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
