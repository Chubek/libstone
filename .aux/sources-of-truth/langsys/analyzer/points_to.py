"""Points-to analysis: Andersen inclusion-based and Steensgaard unification-based pointer analysis, constraint-graph construction."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.analyzer.points_to",
    category="analyzer",
    stage="middle",
    operations=('andersen_analysis', 'steensgaard_analysis', 'query_points_to', 'build_constraint_graph'),
    input_types=('ir_module',),
    output_types=('points_to_graph',),
    description="Points-to analysis: Andersen inclusion-based and Steensgaard unification-based pointer analysis, constraint-graph construction.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
