"""ILKERN memory kernel: card-table tracking."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("card_table")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
