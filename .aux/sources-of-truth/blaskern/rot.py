"""Apply a plane rotation to paired vector elements."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, validate_vector, validate_compatible, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.rot",
    level=1,
    operation="rot",
    dtypes=("float32", "float64"),
    description="Apply a plane rotation: x_i = c*x_i + s*y_i, y_i = -s*x_i + c*y_i",
)

def rot(x: np.ndarray, y: np.ndarray, c: float, s: float) -> tuple[np.ndarray, np.ndarray]:
    """Apply a Givens plane rotation to paired vector elements."""
    validate_vector(x, "x")
    validate_vector(y, "y", min_size=x.size)
    validate_compatible(x, y, "x", "y")
    if x.size != y.size:
        raise ValueError(f"x and y must have the same size, got {x.size} and {y.size}")
    x_new = c * x + s * y
    y_new = -s * x + c * y
    return x_new, y_new
