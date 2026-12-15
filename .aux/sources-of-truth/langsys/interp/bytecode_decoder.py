"""Interp kernel: bytecode decoder.

Decode flat bytecode back into instructions for execution or
disassembly, with operand unpacking and bounds-checked reads.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.bytecode_decoder",
    category="interp",
    stage="lowering",
    operations=("decode_instruction", "decode_stream", "disassemble"),
    input_types=("bytecode", "opcode_table"),
    output_types=("instruction_stream", "disassembly"),
    description="Decode flat bytecode back into instructions for execution or disassembly, with operand unpacking and bounds-checked reads.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
