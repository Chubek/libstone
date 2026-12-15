"""Concurrency kernel: detect data races from IR-level dependence facts."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.concurrency.race_detection",
    category="concurrency",
    stage="analysis",
    operations=(
        "detect_data_races",
        "detect_ordering_hazards",
        "emit_race_report",
    ),
    input_types=("ir", "hb_graph", "alias_summary"),
    output_types=("race_report",),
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
