"""ILKERN aggregate kernel for intrinsic and vector-lowering work."""

from __future__ import annotations

from domainlet.ilkern._forward import forward_kernel


KERNEL = forward_kernel(
    "ilkern.intrinsics",
    category="intrinsics",
    stage="middle",
    operations=(
        "recognize_intrinsics",
        "lift_vectors",
        "pack_lanes",
        "materialize_masks",
        "lower_reductions",
        "canonicalize_shuffle",
    ),
    input_types=("il_module", "vector_ir", "target_features"),
    output_types=("intrinsic_plan", "vector_ir", "lowered_module"),
    description="Aggregate intrinsic recognition, vector lift, lanes, masks, reductions, and shuffles.",
    routes={
        "recognize_intrinsics": (
            "domainlet.langsys.intrinsics.intrinsic_recognition",
            "recognize_intrinsic_idioms",
        ),
        "lift_vectors": ("domainlet.langsys.intrinsics.vector_lift", "lift_vector_ops"),
        "pack_lanes": ("domainlet.langsys.intrinsics.lane_packing", "pack_lanes"),
        "materialize_masks": (
            "domainlet.langsys.intrinsics.mask_materialization",
            "materialize_masks",
        ),
        "lower_reductions": (
            "domainlet.langsys.intrinsics.reduction_lowering",
            "lower_horizontal_ops",
        ),
        "canonicalize_shuffle": (
            "domainlet.langsys.intrinsics.shuffle_canonicalization",
            "canonicalize_shuffle",
        ),
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
