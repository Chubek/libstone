"""Interp kernel: interpreter debugger.

Debugging support for the interpreter: breakpoints on bytecode
offsets, single-stepping, and frame inspection.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.debugger",
    category="interp",
    stage="runtime",
    operations=("set_breakpoint", "single_step", "inspect_frame", "map_source_offset"),
    input_types=("vm_state", "bytecode_module"),
    output_types=("debug_event",),
    description="Debugging support for the interpreter: breakpoints on bytecode offsets, single-stepping, and frame inspection.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
