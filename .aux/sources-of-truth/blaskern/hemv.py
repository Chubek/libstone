"""Hermitian matrix-vector multiplication using one stored triangle."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasError, blas_dtype_from_array,
    validate_vector, validate_matrix, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.hemv",
    level=2,
    operation="hemv",
    dtypes=("complex64", "complex128"),
    description="Hermitian matrix-vector multiplication: y := alpha * A * x + beta * y",
    flags=("uplo",),
)

def hemv(
    alpha: float | complex,
    a: np.ndarray,
    x: np.ndarray,
    beta: float | complex,
    y: np.ndarray,
    uplo: BlasUplo = BlasUplo.UPPER,
) -> np.ndarray:
    """Compute y := alpha * A * x + beta * y for Hermitian A."""
    dtype = validate_matrix(a, "A")
    validate_vector(x, "x")
    validate_vector(y, "y")
    validate_compatible(a, x, "A", "x")
    validate_compatible(x, y, "x", "y")

    n = a.shape[0]
    if a.shape[1] != n:
        raise BlasError(f"A must be square, got {a.shape}")
    if x.size != n:
        raise BlasError(f"x size {x.size} must match A dimension {n}")
    if y.size != n:
        raise BlasError(f"y size {y.size} must match A dimension {n}")

    if uplo == BlasUplo.UPPER:
        a_full = np.triu(a) + np.tril(a, -1).conj().T
    else:
        a_full = np.tril(a) + np.triu(a, 1).conj().T
    return alpha * (a_full @ x) + beta * y
