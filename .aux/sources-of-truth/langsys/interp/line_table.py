"""Interp kernel: line table.

Source-mapping tables for the interpreter: bytecode-offset to
source-position ranges, statement boundaries, and reverse lookup.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.line_table",
    category="interp",
    stage="lowering",
    operations=("record_position", "build_ranges", "lookup_offset", "reverse_lookup"),
    input_types=("bytecode", "source_map"),
    output_types=("line_table",),
    description="Source-mapping tables for the interpreter: bytecode-offset to source-position ranges, statement boundaries, and reverse lookup.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
