"""Concurrency kernel: normalize atomic operations and memory orderings in IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.atomic_normalization",
    category="concurrency",
    stage="lowering",
    operations=(
        "normalize_atomic_ops",
        "canonicalize_memory_order",
        "expand_rmw",
    ),
    input_types=("ir", "memory_model"),
    output_types=("normalized_ir", "atomic_summary"),
    description=__doc__,
    metadata={
        "bridge": {
            "patchable_to_arch": True,
            "upstream_target": "domainlet.bekern.arch",
        },
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
