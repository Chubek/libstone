"""Intrinsics kernel: pack and reshape lanes in vector IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.intrinsics.lane_packing",
    category="intrinsics",
    stage="transform",
    operations=(
        "pack_lanes",
        "reshape_vectors",
        "legalize_widths",
    ),
    input_types=("vector_ir", "lane_model"),
    output_types=("packed_vector_ir", "packing_report"),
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
