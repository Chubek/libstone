"""Interp kernel: stack machine.

Stack-machine execution semantics: operand-stack discipline for
arithmetic, comparison, and load/store opcodes with underflow and
overflow guards.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.stack_vm",
    category="interp",
    stage="runtime",
    operations=("push_operand", "pop_operand", "eval_binop", "guard_stack_limits"),
    input_types=("bytecode", "operand_stack"),
    output_types=("vm_state",),
    description="Stack-machine execution semantics: operand-stack discipline for arithmetic, comparison, and load/store opcodes with underflow and overflow guards.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
