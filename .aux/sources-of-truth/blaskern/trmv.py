"""Triangular matrix-vector multiplication: x := op(A) * x."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasTranspose, BlasDiag, BlasError,
    validate_vector, validate_matrix, apply_transpose, apply_diag, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.trmv",
    level=2,
    operation="trmv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Triangular matrix-vector multiplication: x := op(A) * x",
    flags=("uplo", "transpose", "unit_diagonal"),
)

def trmv(
    a: np.ndarray,
    x: np.ndarray,
    uplo: BlasUplo = BlasUplo.UPPER,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    diag: BlasDiag = BlasDiag.NON_UNIT,
) -> np.ndarray:
    """Compute x := op(A) * x for triangular A."""
    validate_matrix(a, "A")
    validate_vector(x, "x")
    n = a.shape[0]
    if a.shape[1] != n:
        raise BlasError(f"A must be square, got {a.shape}")
    if x.size != n:
        raise BlasError(f"x size {x.size} must match A dimension {n}")

    a_work = apply_diag(a, diag)
    if uplo == BlasUplo.UPPER:
        a_work = np.triu(a_work)
    else:
        a_work = np.tril(a_work)

    a_op = apply_transpose(a_work, trans)
    return a_op @ x
