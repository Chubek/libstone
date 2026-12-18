"""Scaled vector addition: y := alpha * x + y."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, validate_vector, validate_compatible, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.axpy",
    level=1,
    operation="axpy",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Scaled vector addition: y := alpha * x + y",
)

def axpy(alpha: float | complex, x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """Compute y := alpha * x + y."""
    validate_vector(x, "x")
    validate_vector(y, "y", min_size=x.size)
    validate_compatible(x, y, "x", "y")
    if x.size != y.size:
        raise ValueError(f"x and y must have the same size, got {x.size} and {y.size}")
    return alpha * x + y
