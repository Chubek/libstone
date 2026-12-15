"""Interp kernel: register machine.

Register-machine execution semantics: three-operand opcode
evaluation, register-file access rules, and fixed-slot calling.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.register_vm",
    category="interp",
    stage="runtime",
    operations=("read_register", "write_register", "eval_three_address", "check_register_bounds"),
    input_types=("bytecode", "register_file"),
    output_types=("vm_state",),
    description="Register-machine execution semantics: three-operand opcode evaluation, register-file access rules, and fixed-slot calling.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
