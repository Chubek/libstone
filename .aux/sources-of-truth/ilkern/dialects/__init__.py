"""Dialect-based intermediate-language development kernels."""

from .dialect_composition import KERNEL as DIALECT_COMPOSITION_KERNEL
from .dialect_conversion import KERNEL as DIALECT_CONVERSION_KERNEL
from .dialect_evolution import KERNEL as DIALECT_EVOLUTION_KERNEL
from .dialect_pattern_rewriter import KERNEL as DIALECT_PATTERN_REWRITER_KERNEL
from .dialect_verifier import KERNEL as DIALECT_VERIFIER_KERNEL

__all__ = [
    "DIALECT_COMPOSITION_KERNEL",
    "DIALECT_CONVERSION_KERNEL",
    "DIALECT_EVOLUTION_KERNEL",
    "DIALECT_PATTERN_REWRITER_KERNEL",
    "DIALECT_VERIFIER_KERNEL",
]
