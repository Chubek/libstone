"""Run-Time Type Information: emit type-id assignments, type-info tables, and dynamic-cast checking sequences."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.runtime.rtti",
    category="runtime",
    stage="middle",
    operations=('emit_typeid', 'emit_typeinfo', 'dynamic_cast_check', 'emit_base_offset'),
    input_types=('hierarchy_graph', 'type_env'),
    output_types=('rtti_section',),
    description="Run-Time Type Information: emit type-id assignments, type-info tables, and dynamic-cast checking sequences.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
