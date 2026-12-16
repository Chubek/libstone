"""ILKERN memory kernel: semispace collection planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("semispace_plan")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
