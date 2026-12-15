"""Interp kernel: opcode table.

Define an interpreter instruction set: stable opcode numbering, operand
layouts, and the metadata tables encoders and dispatchers consume.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.opcode",
    category="interp",
    stage="lowering",
    operations=("define_opcode", "assign_codes", "layout_operands", "emit_metadata"),
    input_types=("instruction_spec",),
    output_types=("opcode_table",),
    description="Define an interpreter instruction set: stable opcode numbering, operand layouts, and the metadata tables encoders and dispatchers consume.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
