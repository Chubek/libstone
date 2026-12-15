"""Static reachability analysis: flag unreachable code after return/break/continue/panic, detect dead basic blocks in CFG."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.validator.reachability",
    category="validator",
    stage="middle",
    operations=('compute_reachable', 'warn_unreachable_code', 'detect_dead_blocks'),
    input_types=('cfg',),
    output_types=('reachability_report',),
    description="Static reachability analysis: flag unreachable code after return/break/continue/panic, detect dead basic blocks in CFG.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
