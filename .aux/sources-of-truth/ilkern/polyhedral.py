"""ILKERN aggregate kernel for affine/polyhedral analysis and scheduling."""

from __future__ import annotations

from domainlet.ilkern._forward import forward_kernel


KERNEL = forward_kernel(
    "ilkern.polyhedral",
    category="polyhedral",
    stage="middle",
    operations=(
        "detect_scop",
        "build_dependences",
        "compute_schedule",
        "tile_schedule",
        "emit_loop_nest",
    ),
    input_types=("il_module", "loop_nest", "affine_region"),
    output_types=("scop", "dependence_graph", "schedule", "loop_nest"),
    description="Aggregate affine loop analysis, dependence, scheduling, and loop emission.",
    routes={
        "detect_scop": ("domainlet.langsys.polyhedral.scop_detection", "detect_scop"),
        "build_dependences": (
            "domainlet.langsys.polyhedral.dependence",
            "build_memory_dependences",
        ),
        "compute_schedule": ("domainlet.langsys.polyhedral.schedule", "compute_schedule"),
        "tile_schedule": ("domainlet.langsys.polyhedral.tile_schedule", "tile_schedule"),
        "emit_loop_nest": ("domainlet.langsys.polyhedral.ast_generation", "emit_loop_nest"),
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
