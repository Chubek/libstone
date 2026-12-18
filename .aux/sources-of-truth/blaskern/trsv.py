"""Solve a triangular system: op(A) * x = b, overwriting x with the solution."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasTranspose, BlasDiag, BlasError,
    validate_vector, validate_matrix, solve_triangular, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.trsv",
    level=2,
    operation="trsv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Solve triangular system: op(A) * x = b",
    flags=("uplo", "transpose", "unit_diagonal"),
)

def trsv(
    a: np.ndarray,
    b: np.ndarray,
    uplo: BlasUplo = BlasUplo.UPPER,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    diag: BlasDiag = BlasDiag.NON_UNIT,
) -> np.ndarray:
    """Solve op(A) * x = b for triangular A, returning x."""
    validate_matrix(a, "A")
    validate_vector(b, "b")
    n = a.shape[0]
    if a.shape[1] != n:
        raise BlasError(f"A must be square, got {a.shape}")
    if b.size != n:
        raise BlasError(f"b size {b.size} must match A dimension {n}")

    return solve_triangular(a, b, uplo, trans, diag)
