"""Loop unswitching: hoist invariant conditional branches outside loops, duplicating the loop body per branch direction."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.transformer.loop_unswitch",
    category="transformer",
    stage="middle",
    operations=('find_invariant_condition', 'clone_loop_body', 'hoist_branch_outside'),
    input_types=('cfg', 'loop_info'),
    output_types=('cfg',),
    description="Loop unswitching: hoist invariant conditional branches outside loops, duplicating the loop body per branch direction.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
