"""ILKERN aggregate kernel for concurrency and memory-model reasoning."""

from __future__ import annotations

from domainlet.ilkern._forward import forward_kernel


KERNEL = forward_kernel(
    "ilkern.concurrency",
    category="concurrency",
    stage="middle",
    operations=(
        "normalize_atomics",
        "place_barriers",
        "build_happens_before",
        "detect_races",
        "build_task_graph",
    ),
    input_types=("il_module", "cfg", "memory_model"),
    output_types=("concurrency_report", "annotated_module", "task_graph"),
    description="Aggregate atomic normalization, barrier placement, happens-before, and race checks.",
    routes={
        "normalize_atomics": (
            "domainlet.langsys.concurrency.atomic_normalization",
            "normalize_atomic_ops",
        ),
        "place_barriers": (
            "domainlet.langsys.concurrency.barrier_placement",
            "place_barriers",
        ),
        "build_happens_before": (
            "domainlet.langsys.concurrency.happens_before",
            "build_happens_before",
        ),
        "detect_races": ("domainlet.langsys.concurrency.race_detection", "detect_data_races"),
        "build_task_graph": ("domainlet.langsys.concurrency.task_graph", "build_task_graph"),
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
