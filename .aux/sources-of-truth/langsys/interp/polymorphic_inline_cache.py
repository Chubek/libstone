"""Interp kernel: polymorphic inline cache.

Polymorphic inline caches: multi-shape entry recording, megamorphic
transition, and guarded multi-hit dispatch.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.polymorphic_inline_cache",
    category="interp",
    stage="runtime",
    operations=("record_shape", "transition_megamorphic", "guard_multi_hit", "evict_entry"),
    input_types=("call_site", "receiver_shape"),
    output_types=("pic_state",),
    description="Polymorphic inline caches: multi-shape entry recording, megamorphic transition, and guarded multi-hit dispatch.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
