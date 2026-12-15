"""Interp kernel: on-stack replacement.

On-stack replacement: migrate a running interpreter frame to
freshly compiled code, with state transfer and resume handoff.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.osr",
    category="interp",
    stage="runtime",
    operations=("check_osr_point", "transfer_frame_state", "swap_entry", "resume_compiled"),
    input_types=("loop_header", "vm_state"),
    output_types=("osr_frame",),
    description="On-stack replacement: migrate a running interpreter frame to freshly compiled code, with state transfer and resume handoff.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
