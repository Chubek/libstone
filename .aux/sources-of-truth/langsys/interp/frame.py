"""Interp kernel: frame manager.

Call frames for the runtime: activation records, frame chains, and
frame pointer restoration during normal returns and unwinding.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.frame",
    category="interp",
    stage="runtime",
    operations=("push_frame", "pop_frame", "walk_frames", "restore_frame_pointer"),
    input_types=("call_site", "frame_layout"),
    output_types=("frame_chain",),
    description="Call frames for the runtime: activation records, frame chains, and frame pointer restoration during normal returns and unwinding.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
