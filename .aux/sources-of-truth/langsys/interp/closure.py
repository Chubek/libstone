"""Interp kernel: closure support.

Closures and variable capture for the runtime: upvalue links,
captured-cell discipline, and environment over captured bindings.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.closure",
    category="interp",
    stage="runtime",
    operations=("capture_upvalue", "link_cell", "read_captured", "write_captured"),
    input_types=("function", "lexical_scope"),
    output_types=("closure",),
    description="Closures and variable capture for the runtime: upvalue links, captured-cell discipline, and environment over captured bindings.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
