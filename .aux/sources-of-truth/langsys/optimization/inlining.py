"""Optimization kernel: inlining."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.optimization.inlining",
    category="optimization",
    stage="transform",
    operations=("inline_calls", "clone_function_body"),
    input_types=("ir", "callgraph"),
    output_types=("ir",),
    description="Inline hot or trivially small call sites.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
