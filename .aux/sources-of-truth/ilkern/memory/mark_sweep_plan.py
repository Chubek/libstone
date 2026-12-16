"""ILKERN memory kernel: mark-sweep collection planning."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("mark_sweep_plan")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
