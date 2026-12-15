"""Intrinsics kernel: lower horizontal reductions in vector IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.intrinsics.reduction_lowering",
    category="intrinsics",
    stage="lowering",
    operations=(
        "recognize_reductions",
        "build_reduction_trees",
        "lower_horizontal_ops",
    ),
    input_types=("vector_ir", "reduction_shape"),
    output_types=("vector_ir", "reduction_report"),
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
