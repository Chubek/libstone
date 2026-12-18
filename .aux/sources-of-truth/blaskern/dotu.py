r"""Unconjugated complex dot product: \(x^T y\)."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, BlasError, blas_dtype_from_array, validate_vector, validate_compatible, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.dotu",
    level=1,
    operation="dotu",
    dtypes=("complex64", "complex128"),
    description="Unconjugated complex dot product: x^T y",
)

def dotu(x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """Compute the unconjugated complex dot product x^T y."""
    dtype = validate_vector(x, "x")
    validate_vector(y, "y", min_size=x.size)
    validate_compatible(x, y, "x", "y")
    if not np.issubdtype(x.dtype, np.complexfloating):
        raise BlasError(f"dotu requires complex dtype, got {x.dtype}")
    if x.size != y.size:
        raise BlasError(f"x and y must have the same size, got {x.size} and {y.size}")
    return np.dot(x, y)
