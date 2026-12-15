"""Ownership and borrow-checking: track move semantics, borrow lifetimes, and detect use-after-move or mutable aliasing violations."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.validator.ownership",
    category="validator",
    stage="middle",
    operations=('track_ownership', 'check_borrow_lifetime', 'detect_use_after_move', 'check_mut_aliasing'),
    input_types=('mir', 'ownership_constraints'),
    output_types=('borrowck_report',),
    description="Ownership and borrow-checking: track move semantics, borrow lifetimes, and detect use-after-move or mutable aliasing violations.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
