"""Intrinsics kernel: canonicalize lane shuffles and swizzles."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.intrinsics.shuffle_canonicalization",
    category="intrinsics",
    stage="transform",
    operations=(
        "canonicalize_shuffle",
        "fold_lane_permutations",
        "normalize_swizzles",
    ),
    input_types=("vector_ir",),
    output_types=("vector_ir", "shuffle_plan"),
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
