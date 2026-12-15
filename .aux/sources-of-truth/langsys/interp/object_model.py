"""Interp kernel: object model.

Runtime object model for the interpreter: tagged-value boxing and
unboxing, field access, and instance construction.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.object_model",
    category="interp",
    stage="runtime",
    operations=("box_value", "unbox_value", "read_field", "construct_instance"),
    input_types=("runtime_value", "object_layout"),
    output_types=("instance",),
    description="Runtime object model for the interpreter: tagged-value boxing and unboxing, field access, and instance construction.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
