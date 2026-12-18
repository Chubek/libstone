"""Solve triangular systems with multiple right-hand sides."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasSide, BlasUplo, BlasTranspose, BlasDiag, BlasError,
    validate_matrix, apply_transpose, apply_diag, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.trsm",
    level=3,
    operation="trsm",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Solve triangular systems: op(A)*X = alpha*B or X*op(A) = alpha*B",
    flags=("side", "uplo", "transpose", "unit_diagonal"),
)

def trsm(
    alpha: float | complex,
    a: np.ndarray,
    b: np.ndarray,
    side: BlasSide = BlasSide.LEFT,
    uplo: BlasUplo = BlasUplo.UPPER,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    diag: BlasDiag = BlasDiag.NON_UNIT,
) -> np.ndarray:
    """Solve op(A)*X = alpha*B (left) or X*op(A) = alpha*B (right)."""
    validate_matrix(a, "A")
    validate_matrix(b, "B")
    m = a.shape[0]
    if a.shape[1] != m:
        raise BlasError(f"A must be square, got {a.shape}")

    a_work = apply_diag(a, diag)
    if uplo == BlasUplo.UPPER:
        a_work = np.triu(a_work)
    else:
        a_work = np.tril(a_work)

    a_op = apply_transpose(a_work, trans)

    if side == BlasSide.LEFT:
        if b.shape[0] != m:
            raise BlasError(f"B rows {b.shape[0]} must match A dimension {m}")
        return alpha * np.linalg.solve(a_op, b)
    else:
        if b.shape[1] != m:
            raise BlasError(f"B cols {b.shape[1]} must match A dimension {m}")
        return alpha * np.linalg.solve(a_op.T, b.T).T
