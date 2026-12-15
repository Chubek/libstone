"""Concurrency kernel: identify critical sections and lock regions in IR."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.critical_sections",
    category="concurrency",
    stage="analysis",
    operations=(
        "identify_critical_sections",
        "split_lock_regions",
        "estimate_contention",
    ),
    input_types=("ir", "alias_summary"),
    output_types=("critical_region_ir", "lock_report"),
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
