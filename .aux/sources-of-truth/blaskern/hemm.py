"""Multiply by a Hermitian matrix on either the left or right."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasSide, BlasUplo, BlasError, validate_matrix, validate_compatible, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.hemm",
    level=3,
    operation="hemm",
    dtypes=("complex64", "complex128"),
    description="Hermitian matrix multiply: C := alpha*A*B + beta*C or C := alpha*B*A + beta*C",
    flags=("side", "uplo"),
)

def hemm(
    alpha: float | complex,
    a: np.ndarray,
    b: np.ndarray,
    beta: float | complex,
    c: np.ndarray,
    side: BlasSide = BlasSide.LEFT,
    uplo: BlasUplo = BlasUplo.UPPER,
) -> np.ndarray:
    """Compute C := alpha*A*B + beta*C (left) or C := alpha*B*A + beta*C (right)."""
    validate_matrix(a, "A")
    validate_matrix(b, "B")
    validate_matrix(c, "C")
    validate_compatible(a, b, "A", "B")
    validate_compatible(b, c, "B", "C")

    m = a.shape[0]
    if a.shape[1] != m:
        raise BlasError(f"A must be square, got {a.shape}")

    if uplo == BlasUplo.UPPER:
        a_full = np.triu(a) + np.tril(a, -1).conj().T
    else:
        a_full = np.tril(a) + np.triu(a, 1).conj().T

    if side == BlasSide.LEFT:
        if b.shape[0] != m:
            raise BlasError(f"B rows {b.shape[0]} must match A dimension {m} for left multiply")
        return alpha * (a_full @ b) + beta * c
    else:
        if b.shape[1] != m:
            raise BlasError(f"B cols {b.shape[1]} must match A dimension {m} for right multiply")
        return alpha * (b @ a_full) + beta * c
