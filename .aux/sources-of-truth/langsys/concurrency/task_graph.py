"""Concurrency kernel: build task graphs and scheduling hints from parallel IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.task_graph",
    category="concurrency",
    stage="transform",
    operations=(
        "build_task_graph",
        "schedule_ready_sets",
        "balance_work_queues",
    ),
    input_types=("parallel_ir", "cost_model"),
    output_types=("task_graph", "scheduling_hints"),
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
