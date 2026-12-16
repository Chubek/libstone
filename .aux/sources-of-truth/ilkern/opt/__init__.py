"""Optimization-oriented ILKERN kernels."""

from .constant_sccp import KERNEL as CONSTANT_SCCP_KERNEL
from .dead_code import KERNEL as DEAD_CODE_KERNEL
from .value_numbering import KERNEL as VALUE_NUMBERING_KERNEL

__all__ = [
    "CONSTANT_SCCP_KERNEL",
    "DEAD_CODE_KERNEL",
    "VALUE_NUMBERING_KERNEL",
]
