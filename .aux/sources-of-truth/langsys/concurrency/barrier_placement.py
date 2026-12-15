"""Concurrency kernel: place abstract barriers and fences in IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.barrier_placement",
    category="concurrency",
    stage="lowering",
    operations=(
        "place_barriers",
        "insert_fences",
        "hoist_safepoints",
    ),
    input_types=("ir", "hb_graph"),
    output_types=("barrier_ir", "sync_report"),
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
