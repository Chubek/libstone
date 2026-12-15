"""Interp kernel: tail-call handling.

Proper tail calls in the interpreter: caller-frame reuse on
self-tail and mutual-tail sequences, and loop-back conversion.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.tail_call",
    category="interp",
    stage="runtime",
    operations=("detect_tail_position", "reuse_caller_frame", "convert_to_loop", "run_tail_sequence"),
    input_types=("call_site", "frame_layout"),
    output_types=("vm_state",),
    description="Proper tail calls in the interpreter: caller-frame reuse on self-tail and mutual-tail sequences, and loop-back conversion.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
