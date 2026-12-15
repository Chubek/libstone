"""Intrinsics kernel: materialize predicate masks in vector IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.intrinsics.mask_materialization",
    category="intrinsics",
    stage="lowering",
    operations=(
        "materialize_masks",
        "canonicalize_predicates",
        "guard_vector_ops",
    ),
    input_types=("vector_ir", "predicate_model"),
    output_types=("masked_vector_ir", "mask_report"),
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
