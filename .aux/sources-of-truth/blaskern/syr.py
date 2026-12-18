"""Symmetric rank-1 update: A := A + alpha * x * x^T."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasError, validate_vector, validate_matrix, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.syr",
    level=2,
    operation="syr",
    dtypes=("float32", "float64"),
    description="Symmetric rank-1 update: A := A + alpha * x * x^T",
    flags=("uplo",),
)

def syr(
    alpha: float, x: np.ndarray, a: np.ndarray, uplo: BlasUplo = BlasUplo.UPPER
) -> np.ndarray:
    """Compute A := A + alpha * x * x^T for symmetric A."""
    validate_vector(x, "x")
    validate_matrix(a, "A")
    n = a.shape[0]
    if a.shape[1] != n:
        raise BlasError(f"A must be square, got {a.shape}")
    if x.size != n:
        raise BlasError(f"x size {x.size} must match A dimension {n}")

    update = alpha * np.outer(x, x)
    result = a + update
    if uplo == BlasUplo.UPPER:
        result = np.triu(result) + np.triu(result, 1).T
    else:
        result = np.tril(result) + np.tril(result, -1).T
    return result
