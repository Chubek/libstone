"""Interp kernel: method dispatch.

Method resolution at runtime: class-hierarchy lookup, MRO walking,
and cached method-slot binding for instance calls.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.method_dispatch",
    category="interp",
    stage="runtime",
    operations=("lookup_method", "walk_mro", "bind_method_slot", "call_bound"),
    input_types=("receiver", "method_table"),
    output_types=("method_binding",),
    description="Method resolution at runtime: class-hierarchy lookup, MRO walking, and cached method-slot binding for instance calls.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
