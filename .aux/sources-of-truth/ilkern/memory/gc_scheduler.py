"""ILKERN memory kernel: GC work scheduler planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("gc_scheduler")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
