"""ISL-backed polyhedral analysis kernels for language-system domainlets."""

from __future__ import annotations

from domainlet.langsys.polyhedral.access_relation import KERNEL as ACCESS_RELATION_KERNEL
from domainlet.langsys.polyhedral.ast_generation import KERNEL as AST_GENERATION_KERNEL
from domainlet.langsys.polyhedral.array_partition import KERNEL as ARRAY_PARTITION_KERNEL
from domainlet.langsys.polyhedral.dependence import KERNEL as DEPENDENCE_KERNEL
from domainlet.langsys.polyhedral.dependence_closure import KERNEL as DEPENDENCE_CLOSURE_KERNEL
from domainlet.langsys.polyhedral.footprint import KERNEL as FOOTPRINT_KERNEL
from domainlet.langsys.polyhedral.iteration_domain import KERNEL as ITERATION_DOMAIN_KERNEL
from domainlet.langsys.polyhedral.parameter_context import KERNEL as PARAMETER_CONTEXT_KERNEL
from domainlet.langsys.polyhedral.parallelism import KERNEL as PARALLELISM_KERNEL
from domainlet.langsys.polyhedral.polly_bridge import KERNEL as POLLY_BRIDGE_KERNEL
from domainlet.langsys.polyhedral.scop_detection import KERNEL as SCOP_DETECTION_KERNEL
from domainlet.langsys.polyhedral.schedule_legality import KERNEL as SCHEDULE_LEGALITY_KERNEL
from domainlet.langsys.polyhedral.schedule_normalization import KERNEL as SCHEDULE_NORMALIZATION_KERNEL
from domainlet.langsys.polyhedral.schedule import KERNEL as SCHEDULE_KERNEL
from domainlet.langsys.polyhedral.schedule_transform import KERNEL as SCHEDULE_TRANSFORM_KERNEL
from domainlet.langsys.polyhedral.scattering import KERNEL as SCATTERING_KERNEL
from domainlet.langsys.polyhedral.tile_schedule import KERNEL as TILE_SCHEDULE_KERNEL

POLYHEDRAL_KERNELS = (
    ITERATION_DOMAIN_KERNEL,
    SCHEDULE_KERNEL,
    ACCESS_RELATION_KERNEL,
    DEPENDENCE_KERNEL,
    SCHEDULE_LEGALITY_KERNEL,
    SCHEDULE_NORMALIZATION_KERNEL,
    TILE_SCHEDULE_KERNEL,
    FOOTPRINT_KERNEL,
    PARAMETER_CONTEXT_KERNEL,
    DEPENDENCE_CLOSURE_KERNEL,
    SCATTERING_KERNEL,
    ARRAY_PARTITION_KERNEL,
    SCOP_DETECTION_KERNEL,
    PARALLELISM_KERNEL,
    SCHEDULE_TRANSFORM_KERNEL,
    AST_GENERATION_KERNEL,
    POLLY_BRIDGE_KERNEL,
)

__all__ = [
    "ACCESS_RELATION_KERNEL",
    "AST_GENERATION_KERNEL",
    "ARRAY_PARTITION_KERNEL",
    "DEPENDENCE_CLOSURE_KERNEL",
    "DEPENDENCE_KERNEL",
    "FOOTPRINT_KERNEL",
    "ITERATION_DOMAIN_KERNEL",
    "PARAMETER_CONTEXT_KERNEL",
    "PARALLELISM_KERNEL",
    "POLLY_BRIDGE_KERNEL",
    "POLYHEDRAL_KERNELS",
    "SCATTERING_KERNEL",
    "SCOP_DETECTION_KERNEL",
    "SCHEDULE_KERNEL",
    "SCHEDULE_LEGALITY_KERNEL",
    "SCHEDULE_NORMALIZATION_KERNEL",
    "SCHEDULE_TRANSFORM_KERNEL",
    "TILE_SCHEDULE_KERNEL",
]
