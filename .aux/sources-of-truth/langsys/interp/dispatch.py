"""Interp kernel: dispatch loop.

Opcode dispatch strategies for the interpreter main loop: computed
goto-style table dispatch, switch dispatch, and direct-threading.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.dispatch",
    category="interp",
    stage="runtime",
    operations=("select_strategy", "build_dispatch_table", "thread_code", "step_frame"),
    input_types=("opcode_table", "bytecode"),
    output_types=("dispatch_loop",),
    description="Opcode dispatch strategies for the interpreter main loop: computed goto-style table dispatch, switch dispatch, and direct-threading.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
