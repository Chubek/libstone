"""Memory-management and garbage-collection ILKERN kernels."""

from .allocator_ffi import KERNEL as ALLOCATOR_FFI_KERNEL
from .bump_allocator import KERNEL as BUMP_ALLOCATOR_KERNEL
from .card_table import KERNEL as CARD_TABLE_KERNEL
from .freelist_allocator import KERNEL as FREELIST_ALLOCATOR_KERNEL
from .gc_scheduler import KERNEL as GC_SCHEDULER_KERNEL
from .generational_plan import KERNEL as GENERATIONAL_PLAN_KERNEL
from .immix_space import KERNEL as IMMIX_SPACE_KERNEL
from .large_object_space import KERNEL as LARGE_OBJECT_SPACE_KERNEL
from .mark_sweep_plan import KERNEL as MARK_SWEEP_PLAN_KERNEL
from .satb_barrier import KERNEL as SATB_BARRIER_KERNEL
from .semispace_plan import KERNEL as SEMISPACE_PLAN_KERNEL
from .write_barrier import KERNEL as WRITE_BARRIER_KERNEL

__all__ = [
    "ALLOCATOR_FFI_KERNEL",
    "BUMP_ALLOCATOR_KERNEL",
    "CARD_TABLE_KERNEL",
    "FREELIST_ALLOCATOR_KERNEL",
    "GC_SCHEDULER_KERNEL",
    "GENERATIONAL_PLAN_KERNEL",
    "IMMIX_SPACE_KERNEL",
    "LARGE_OBJECT_SPACE_KERNEL",
    "MARK_SWEEP_PLAN_KERNEL",
    "SATB_BARRIER_KERNEL",
    "SEMISPACE_PLAN_KERNEL",
    "WRITE_BARRIER_KERNEL",
]
