"""Interp kernel: environment chain.

Lexical environments for the evaluator: scope chains, block scoping,
and declaration shadowing discipline.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.environment_chain",
    category="interp",
    stage="runtime",
    operations=("push_scope", "pop_scope", "declare_binding", "resolve_lexical"),
    input_types=("scope_tree",),
    output_types=("environment",),
    description="Lexical environments for the evaluator: scope chains, block scoping, and declaration shadowing discipline.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
