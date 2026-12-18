"""Scale a vector: x := alpha * x."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, validate_vector, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.scal",
    level=1,
    operation="scal",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Scale a vector: x := alpha * x",
)

def scal(alpha: float | complex, x: np.ndarray) -> np.ndarray:
    """Compute x := alpha * x."""
    validate_vector(x, "x")
    return alpha * x
