"""ILKERN memory kernel: generational collection planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("generational_plan")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
