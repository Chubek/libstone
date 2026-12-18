"""Hermitian rank-2 update: A := A + alpha*x*y^H + conj(alpha)*y*x^H."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasError, validate_vector, validate_matrix, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.her2",
    level=2,
    operation="her2",
    dtypes=("complex64", "complex128"),
    description="Hermitian rank-2 update: A := A + alpha*x*y^H + conj(alpha)*y*x^H",
    flags=("uplo",),
)

def her2(
    alpha: complex, x: np.ndarray, y: np.ndarray, a: np.ndarray,
    uplo: BlasUplo = BlasUplo.UPPER,
) -> np.ndarray:
    """Compute A := A + alpha*x*y^H + conj(alpha)*y*x^H for Hermitian A."""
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

    update = alpha * np.outer(x, y.conj()) + np.conj(alpha) * np.outer(y, x.conj())
    result = a + update
    if uplo == BlasUplo.UPPER:
        result = np.triu(result) + np.triu(result, 1).conj().T
    else:
        result = np.tril(result) + np.tril(result, -1).conj().T
    return result
