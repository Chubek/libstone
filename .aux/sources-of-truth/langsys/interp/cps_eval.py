"""Interp kernel: continuation-passing evaluator.

CPS evaluation: transform evaluation into explicit continuation
closures, enabling deep-recursion-safe execution without growing
the host stack.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.cps_eval",
    category="interp",
    stage="runtime",
    operations=("build_continuation", "apply_continuation", "trampoline_step", "run_cps"),
    input_types=("ast", "continuation"),
    output_types=("eval_result",),
    description="CPS evaluation: transform evaluation into explicit continuation closures, enabling deep-recursion-safe execution without growing the host stack.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
