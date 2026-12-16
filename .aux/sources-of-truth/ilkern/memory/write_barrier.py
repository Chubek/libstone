"""ILKERN memory kernel: write barrier lowering."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("write_barrier")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
