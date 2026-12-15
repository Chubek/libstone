"""Interp kernel: call counting.

Hotness instrumentation for tiered execution: per-function and
per-loop-backedge counters, threshold state machine, and
compilation-request triggers.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.call_counter",
    category="interp",
    stage="runtime",
    operations=("increment_counter", "check_threshold", "mark_hot", "request_tier_up"),
    input_types=("call_site", "counter_state"),
    output_types=("hotness_report",),
    description="Hotness instrumentation for tiered execution: per-function and per-loop-backedge counters, threshold state machine, and compilation-request triggers.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
