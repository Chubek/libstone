"""Interp kernel: bytecode peephole.

Peephole rewrites on the bytecode stream: adjacent-opcode folding,
redundant-store elimination, and jump-to-jump threading.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.peephole",
    category="interp",
    stage="transform",
    operations=("fold_adjacent", "eliminate_redundant_store", "thread_jumps", "rewrite_stream"),
    input_types=("bytecode", "opcode_table"),
    output_types=("bytecode", "rewrite_report"),
    description="Peephole rewrites on the bytecode stream: adjacent-opcode folding, redundant-store elimination, and jump-to-jump threading.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
