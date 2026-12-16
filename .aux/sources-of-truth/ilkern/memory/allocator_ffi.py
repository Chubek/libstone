"""ILKERN memory kernel: DomMEMTk allocator FFI bridge."""

from __future__ import annotations

from ._model import make_memory_kernel

KERNEL = make_memory_kernel("allocator_ffi")
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
