"""Intrinsics kernel: recognize intrinsic-shaped idioms in IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.intrinsics.intrinsic_recognition",
    category="intrinsics",
    stage="semantic",
    operations=(
        "recognize_intrinsic_idioms",
        "classify_builtin_patterns",
        "tag_lowerable_ops",
    ),
    input_types=("ir", "target_profile"),
    output_types=("intrinsic_ir", "recognition_report"),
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
