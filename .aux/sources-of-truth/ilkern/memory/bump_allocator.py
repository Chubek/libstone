"""ILKERN memory kernel: bump-pointer allocator planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("bump_allocator")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
