"""Interp kernel: resource limits.

Execution budgets for the interpreter: step limits, fuel exhaustion
traps, and watchdog-driven abort with structured diagnostics.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.resource_limits",
    category="interp",
    stage="runtime",
    operations=("set_step_budget", "consume_fuel", "check_watchdog", "abort_with_report"),
    input_types=("vm_state", "limit_config"),
    output_types=("limit_report",),
    description="Execution budgets for the interpreter: step limits, fuel exhaustion traps, and watchdog-driven abort with structured diagnostics.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
