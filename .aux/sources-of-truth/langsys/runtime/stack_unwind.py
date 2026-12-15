"""Stack-unwinding engine: walk call frames, restore callee-saved registers, locate exception handlers via LSDA tables."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.runtime.stack_unwind",
    category="runtime",
    stage="middle",
    operations=('unwind_frame', 'restore_callee_saved', 'find_handler', 'phase1_search'),
    input_types=('call_stack', 'exception_table', 'frame_layout'),
    output_types=('unwind_state',),
    description="Stack-unwinding engine: walk call frames, restore callee-saved registers, locate exception handlers via LSDA tables.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
