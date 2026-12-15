"""Intrinsics kernel: lift scalar IR into abstract vector form."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.intrinsics.vector_lift",
    category="intrinsics",
    stage="transform",
    operations=(
        "lift_vector_ops",
        "widen_scalars",
        "synthesize_lane_types",
    ),
    input_types=("ir", "vector_profile"),
    output_types=("vector_ir", "vector_plan"),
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
