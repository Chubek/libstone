"""Exception-handling table emission: build try/catch ranges, landing pads, and language-specific data area (LSDA) for unwinding."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.generator.exception_table",
    category="generator",
    stage="middle",
    operations=('build_try_range', 'build_catch_clause', 'emit_lsda', 'sort_ranges'),
    input_types=('ir_try_catch', 'cfg'),
    output_types=('exception_table', 'lsda_section'),
    description="Exception-handling table emission: build try/catch ranges, landing pads, and language-specific data area (LSDA) for unwinding.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
