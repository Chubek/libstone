"""Concurrency kernel: model and prune schedule interleavings."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.interleaving_model",
    category="concurrency",
    stage="analysis",
    operations=(
        "enumerate_interleavings",
        "prune_equivalent_orders",
        "compress_schedule_space",
    ),
    input_types=("task_graph", "constraints"),
    output_types=("interleaving_model", "diagnostics"),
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
