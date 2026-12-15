"""Interp kernel: bytecode verifier.

Verify bytecode before first execution: reachable max stack depth,
in-range jump targets, consistent type states, and operand bounds.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.bytecode_verifier",
    category="interp",
    stage="analysis",
    operations=("check_stack_depth", "check_jump_targets", "check_type_state", "check_operand_bounds"),
    input_types=("bytecode", "opcode_table"),
    output_types=("verification_report",),
    description="Verify bytecode before first execution: reachable max stack depth, in-range jump targets, consistent type states, and operand bounds.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
