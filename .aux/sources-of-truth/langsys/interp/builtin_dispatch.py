"""Interp kernel: builtin dispatch.

Builtin-function lookup for the interpreter: builtin table
population, arity checking, and fast-path dispatch to host
implementations of core routines.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.builtin_dispatch",
    category="interp",
    stage="runtime",
    operations=("register_builtin", "check_arity", "dispatch_builtin", "fallback_slowpath"),
    input_types=("builtin_table", "call_site"),
    output_types=("builtin_result",),
    description="Builtin-function lookup for the interpreter: builtin table population, arity checking, and fast-path dispatch to host implementations of core routines.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
