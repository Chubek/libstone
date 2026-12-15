"""Concurrency kernel: happens-before graph construction from IR-level synchronization."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.happens_before",
    category="concurrency",
    stage="analysis",
    operations=(
        "build_happens_before",
        "infer_sync_edges",
        "summarize_ordering",
    ),
    input_types=("ir", "memory_model"),
    output_types=("hb_graph", "hb_summary"),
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
