"""IR-level invariant validation: verify SSA well-formedness, phi-node placement, def-use chain consistency, and dominator tree integrity."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.validator.ir_invariants",
    category="validator",
    stage="middle",
    operations=('check_ssa_properties', 'check_phi_consistency', 'check_def_use_wellformedness', 'check_dominator_tree'),
    input_types=('ir_function',),
    output_types=('ir_invariant_report',),
    description="IR-level invariant validation: verify SSA well-formedness, phi-node placement, def-use chain consistency, and dominator tree integrity.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
