"""IR kernel: value numbering."""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.ir.value_numbering",
    category="ir",
    stage="analysis",
    operations=("assign_values", "fold_equivalences"),
    input_types=("cfg", "ssa_cfg"),
    output_types=("vn_table",),
    description="Assign congruence classes to equivalent expressions.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
