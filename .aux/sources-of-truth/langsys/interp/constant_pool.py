"""Interp kernel: constant pool.

Runtime constant pool: interning of literals, deduplication, and
stable constant-id lookup for load instructions.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.constant_pool",
    category="interp",
    stage="runtime",
    operations=("intern_constant", "dedupe_constants", "lookup_constant", "compact_pool"),
    input_types=("literal_stream",),
    output_types=("constant_pool",),
    description="Runtime constant pool: interning of literals, deduplication, and stable constant-id lookup for load instructions.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
