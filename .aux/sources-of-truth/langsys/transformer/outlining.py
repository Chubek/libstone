"""Function outlining: extract cold or rarely-executed code regions into separate functions to improve I-cache density."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.transformer.outlining",
    category="transformer",
    stage="middle",
    operations=('find_cold_region', 'extract_to_function', 'insert_call', 'remap_returns'),
    input_types=('cfg', 'profile_data'),
    output_types=('cfg',),
    description="Function outlining: extract cold or rarely-executed code regions into separate functions to improve I-cache density.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
