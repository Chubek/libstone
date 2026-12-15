"""Definite-initialization analysis: ensure every local variable is assigned before first read on all CFG paths."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.validator.initialization",
    category="validator",
    stage="middle",
    operations=('track_definiteness', 'check_before_use', 'warn_uninitialized'),
    input_types=('cfg', 'def_use_graph'),
    output_types=('init_report',),
    description="Definite-initialization analysis: ensure every local variable is assigned before first read on all CFG paths.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
