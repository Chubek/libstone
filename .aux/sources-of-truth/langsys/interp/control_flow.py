"""Interp kernel: control flow.

Control-transfer opcodes for the interpreter: branches, forward and
backward jump patching, call-site chaining, and return sequences.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.control_flow",
    category="interp",
    stage="runtime",
    operations=("eval_branch", "patch_jump", "chain_calls", "sequence_returns"),
    input_types=("bytecode", "vm_state"),
    output_types=("vm_state",),
    description="Control-transfer opcodes for the interpreter: branches, forward and backward jump patching, call-site chaining, and return sequences.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
