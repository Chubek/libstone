"""Interp kernel: inline cache.

Runtime inline caches: per-call-site shape/type guard, cache fill,
and miss handling for monomorphic sites.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.inline_cache",
    category="interp",
    stage="runtime",
    operations=("guard_shape", "fill_cache", "probe_cache", "handle_miss"),
    input_types=("call_site", "receiver_shape"),
    output_types=("cached_binding",),
    description="Runtime inline caches: per-call-site shape/type guard, cache fill, and miss handling for monomorphic sites.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
