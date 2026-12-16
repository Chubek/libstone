"""ILKERN memory kernel: large object space planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("large_object_space")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
