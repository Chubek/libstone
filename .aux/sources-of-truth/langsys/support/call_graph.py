"""Call-graph construction: build from IR call sites, compute strongly-connected components, topologically sort for bottom-up passes."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.support.call_graph",
    category="support",
    stage="middle",
    operations=('build_from_ir', 'compute_scc', 'topological_sort', 'detect_recursion'),
    input_types=('ir_module',),
    output_types=('call_graph', 'scc_list'),
    description="Call-graph construction: build from IR call sites, compute strongly-connected components, topologically sort for bottom-up passes.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
