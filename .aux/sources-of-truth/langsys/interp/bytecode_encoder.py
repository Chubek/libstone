"""Interp kernel: bytecode encoder.

Assemble an instruction stream into flat bytecode: operand packing,
jump-label resolution, and unit assembly.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.bytecode_encoder",
    category="interp",
    stage="lowering",
    operations=("encode_instruction", "resolve_labels", "pack_operands", "assemble_unit"),
    input_types=("instruction_stream", "opcode_table"),
    output_types=("bytecode",),
    description="Assemble an instruction stream into flat bytecode: operand packing, jump-label resolution, and unit assembly.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
