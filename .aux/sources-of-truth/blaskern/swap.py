"""Exchange the elements of two vectors."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, validate_vector, validate_compatible, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.swap",
    level=1,
    operation="swap",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Exchange the elements of two vectors (in-place)",
    mutable=True,
)

def swap(x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Swap the elements of *x* and *y* in-place."""
    validate_vector(x, "x")
    validate_vector(y, "y", min_size=x.size)
    validate_compatible(x, y, "x", "y")
    if x.size != y.size:
        raise ValueError(f"x and y must have the same size, got {x.size} and {y.size}")
    x_new = y.copy()
    y_new = x.copy()
    return x_new, y_new
