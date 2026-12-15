"""Generic lattice operations: meet, join, partial-order comparison, and transfer-function enumeration for abstract interpretation."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.support.lattice_ops",
    category="support",
    stage="middle",
    operations=('compute_meet', 'compute_join', 'check_partial_order', 'enumerate_transfer'),
    input_types=('lattice_elements', 'transfer_functions'),
    output_types=('result_element',),
    description="Generic lattice operations: meet, join, partial-order comparison, and transfer-function enumeration for abstract interpretation.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
