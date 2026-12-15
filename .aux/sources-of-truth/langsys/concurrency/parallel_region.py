"""Concurrency kernel: extract parallel regions from IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.parallel_region",
    category="concurrency",
    stage="transform",
    operations=(
        "extract_parallel_regions",
        "outline_parallel_blocks",
        "annotate_spawn_points",
    ),
    input_types=("ir", "dependence_graph"),
    output_types=("parallel_ir", "parallel_report"),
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
