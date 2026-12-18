"""Unconjugated complex general rank-1 update: A := A + alpha * x * y^T."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasError, validate_vector, validate_matrix, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.geru",
    level=2,
    operation="geru",
    dtypes=("complex64", "complex128"),
    description="Unconjugated complex general rank-1 update: A := A + alpha * x * y^T",
)

def geru(alpha: complex, x: np.ndarray, y: np.ndarray, a: np.ndarray) -> np.ndarray:
    """Compute A := A + alpha * x * y^T (unconjugated)."""
    validate_vector(x, "x")
    validate_vector(y, "y")
    validate_matrix(a, "A")
    m, n = a.shape
    if x.size != m:
        raise BlasError(f"x size {x.size} must match A rows {m}")
    if y.size != n:
        raise BlasError(f"y size {y.size} must match A cols {n}")
    return a + alpha * np.outer(x, y)
