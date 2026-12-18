"""Solve a triangular band system."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasTranspose, BlasDiag, BlasLayout, BlasError,
    validate_vector, validate_matrix, solve_triangular, band_to_dense, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.tbsv",
    level=2,
    operation="tbsv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Solve triangular band system: op(A) * x = b",
    flags=("uplo", "transpose", "unit_diagonal", "k"),
)

def tbsv(
    ab: np.ndarray,
    b: np.ndarray,
    k: int,
    uplo: BlasUplo = BlasUplo.UPPER,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    diag: BlasDiag = BlasDiag.NON_UNIT,
    layout: BlasLayout = BlasLayout.COL_MAJOR,
) -> np.ndarray:
    """Solve op(A) * x = b for a triangular band matrix A."""
    validate_matrix(ab, "ab")
    validate_vector(b, "b")
    n = b.size

    if uplo == BlasUplo.UPPER:
        a_dense = band_to_dense(ab, 0, k, n, layout)
    else:
        a_dense = band_to_dense(ab, k, 0, n, layout)

    return solve_triangular(a_dense, b, uplo, trans, diag)
