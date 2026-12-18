r"""Conjugated complex dot product: \(x^H y\)."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, BlasError, blas_dtype_from_array, validate_vector, validate_compatible, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.dotc",
    level=1,
    operation="dotc",
    dtypes=("complex64", "complex128"),
    description="Conjugated complex dot product: x^H y",
)

def dotc(x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """Compute the conjugated complex dot product x^H y."""
    dtype = validate_vector(x, "x")
    validate_vector(y, "y", min_size=x.size)
    validate_compatible(x, y, "x", "y")
    if not np.issubdtype(x.dtype, np.complexfloating):
        raise BlasError(f"dotc requires complex dtype, got {x.dtype}")
    if x.size != y.size:
        raise BlasError(f"x and y must have the same size, got {x.size} and {y.size}")
    return np.vdot(x, y)
