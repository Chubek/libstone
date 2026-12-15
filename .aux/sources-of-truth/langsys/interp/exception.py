"""Interp kernel: exception handling.

Interpreter exception semantics: handler stack maintenance, catch
dispatch on a thrown error, and resume-point restoration.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.exception",
    category="interp",
    stage="runtime",
    operations=("push_handler", "throw_error", "dispatch_catch", "restore_resume_point"),
    input_types=("handler_frame", "thrown_error"),
    output_types=("catch_action",),
    description="Interpreter exception semantics: handler stack maintenance, catch dispatch on a thrown error, and resume-point restoration.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
