"""ILKERN memory kernel: Immix space layout planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("immix_space")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
