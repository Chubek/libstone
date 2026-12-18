"""Solve a triangular system using packed storage."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasTranspose, BlasDiag, BlasError,
    validate_vector, solve_triangular, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.tpsv",
    level=2,
    operation="tpsv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Solve triangular system using packed storage: op(A) * x = b",
    flags=("uplo", "transpose", "unit_diagonal"),
)

def _packed_to_dense(ap: np.ndarray, n: int, uplo: BlasUplo) -> np.ndarray:
    a = np.zeros((n, n), dtype=ap.dtype)
    if uplo == BlasUplo.UPPER:
        k = 0
        for j in range(n):
            for i in range(j + 1):
                a[i, j] = ap[k]
                k += 1
    else:
        k = 0
        for j in range(n):
            for i in range(j, n):
                a[i, j] = ap[k]
                k += 1
    return a

def tpsv(
    ap: np.ndarray,
    b: np.ndarray,
    uplo: BlasUplo = BlasUplo.UPPER,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    diag: BlasDiag = BlasDiag.NON_UNIT,
) -> np.ndarray:
    """Solve op(A) * x = b for triangular A in packed storage."""
    validate_vector(b, "b")
    n = b.size
    expected = (n * (n + 1)) // 2
    if ap.size != expected:
        raise BlasError(f"packed storage size {ap.size} does not match n={n} (expected {expected})")

    a_dense = _packed_to_dense(ap, n, uplo)
    return solve_triangular(a_dense, b, uplo, trans, diag)
