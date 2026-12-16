"""Analysis-oriented ILKERN kernels bridging fekern/langsys analyses."""

from .alias_points_to import KERNEL as ALIAS_POINTS_TO_KERNEL
from .dataflow_facts import KERNEL as DATAFLOW_FACTS_KERNEL
from .escape_nullability import KERNEL as ESCAPE_NULLABILITY_KERNEL
from .taint_flow import KERNEL as TAINT_FLOW_KERNEL

__all__ = [
    "ALIAS_POINTS_TO_KERNEL",
    "DATAFLOW_FACTS_KERNEL",
    "ESCAPE_NULLABILITY_KERNEL",
    "TAINT_FLOW_KERNEL",
]
