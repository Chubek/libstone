"""Triangular matrix-vector multiplication using packed storage."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasTranspose, BlasDiag, BlasError,
    validate_vector, apply_transpose, apply_diag, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.tpmv",
    level=2,
    operation="tpmv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Triangular matrix-vector multiplication using packed storage: x := op(A) * x",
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

def tpmv(
    ap: np.ndarray,
    x: np.ndarray,
    uplo: BlasUplo = BlasUplo.UPPER,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    diag: BlasDiag = BlasDiag.NON_UNIT,
) -> np.ndarray:
    """Compute x := op(A) * x for triangular A in packed storage."""
    validate_vector(x, "x")
    n = x.size
    expected = (n * (n + 1)) // 2
    if ap.size != expected:
        raise BlasError(f"packed storage size {ap.size} does not match n={n} (expected {expected})")

    a_dense = _packed_to_dense(ap, n, uplo)
    a_work = apply_diag(a_dense, diag)
    if uplo == BlasUplo.UPPER:
        a_work = np.triu(a_work)
    else:
        a_work = np.tril(a_work)

    a_op = apply_transpose(a_work, trans)
    return a_op @ x
