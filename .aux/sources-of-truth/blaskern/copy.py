"""Copy one vector into another."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, validate_vector, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.copy",
    level=1,
    operation="copy",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Copy one vector into another",
)

def copy(x: np.ndarray) -> np.ndarray:
    """Return a copy of *x*."""
    validate_vector(x, "x")
    return x.copy()
