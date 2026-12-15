"""Interp kernel: tree-walking evaluator.

Tree-walking evaluation of an AST: environment-chained variable
lookup, statement sequencing, and expression reduction.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.tree_eval",
    category="interp",
    stage="runtime",
    operations=("eval_expression", "exec_statement", "lookup_scoped", "reduce_node"),
    input_types=("ast", "environment"),
    output_types=("eval_result",),
    description="Tree-walking evaluation of an AST: environment-chained variable lookup, statement sequencing, and expression reduction.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
