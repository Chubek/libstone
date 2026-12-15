"""IR kernel: def-use graph construction."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.def_use_graph",
    category="ir",
    stage="analysis",
    operations=("build_def_use", "track_uses"),
    input_types=("ssa_cfg",),
    output_types=("def_use_graph",),
    description="Link definitions to all reachable uses.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
