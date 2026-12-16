"""ILKERN memory kernel: free-list allocator planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("freelist_allocator")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
