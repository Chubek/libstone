"""Symmetric rank-2 update: A := A + alpha * x * y^T + alpha * y * x^T."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasError, validate_vector, validate_matrix, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.syr2",
    level=2,
    operation="syr2",
    dtypes=("float32", "float64"),
    description="Symmetric rank-2 update: A := A + alpha*x*y^T + alpha*y*x^T",
    flags=("uplo",),
)

def syr2(
    alpha: float, x: np.ndarray, y: np.ndarray, a: np.ndarray,
    uplo: BlasUplo = BlasUplo.UPPER,
) -> np.ndarray:
    """Compute A := A + alpha*x*y^T + alpha*y*x^T for symmetric A."""
    validate_vector(x, "x")
    validate_vector(y, "y")
    validate_matrix(a, "A")
    n = a.shape[0]
    if a.shape[1] != n:
        raise BlasError(f"A must be square, got {a.shape}")
    if x.size != n:
        raise BlasError(f"x size {x.size} must match A dimension {n}")
    if y.size != n:
        raise BlasError(f"y size {y.size} must match A dimension {n}")

    update = alpha * np.outer(x, y) + alpha * np.outer(y, x)
    result = a + update
    if uplo == BlasUplo.UPPER:
        result = np.triu(result) + np.triu(result, 1).T
    else:
        result = np.tril(result) + np.tril(result, -1).T
    return result
