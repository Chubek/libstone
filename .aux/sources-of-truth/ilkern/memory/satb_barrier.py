"""ILKERN memory kernel: SATB barrier queue planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("satb_barrier")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
