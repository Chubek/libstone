"""Interp kernel: deoptimization support.

Deoptimization: bail out of compiled code back to the interpreter,
reconstructing interpreter frames from compiled-frame state maps.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.deopt",
    category="interp",
    stage="runtime",
    operations=("bailout_to_interp", "reconstruct_frame", "flush_caches", "resume_interpreted"),
    input_types=("compiled_frame", "state_map"),
    output_types=("interpreter_frame",),
    description="Deoptimization: bail out of compiled code back to the interpreter, reconstructing interpreter frames from compiled-frame state maps.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
