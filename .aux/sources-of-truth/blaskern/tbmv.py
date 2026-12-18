"""Triangular band-matrix-vector multiplication."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasUplo, BlasTranspose, BlasDiag, BlasLayout, BlasError,
    validate_vector, validate_matrix, apply_transpose, apply_diag,
    band_to_dense, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.tbmv",
    level=2,
    operation="tbmv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Triangular band-matrix-vector multiplication: x := op(A) * x",
    flags=("uplo", "transpose", "unit_diagonal", "k"),
)

def tbmv(
    ab: np.ndarray,
    x: np.ndarray,
    k: int,
    uplo: BlasUplo = BlasUplo.UPPER,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    diag: BlasDiag = BlasDiag.NON_UNIT,
    layout: BlasLayout = BlasLayout.COL_MAJOR,
) -> np.ndarray:
    """Compute x := op(A) * x for a triangular band matrix."""
    validate_matrix(ab, "ab")
    validate_vector(x, "x")
    n = x.size

    if uplo == BlasUplo.UPPER:
        a_dense = band_to_dense(ab, 0, k, n, layout)
    else:
        a_dense = band_to_dense(ab, k, 0, n, layout)

    a_work = apply_diag(a_dense, diag)
    if uplo == BlasUplo.UPPER:
        a_work = np.triu(a_work)
    else:
        a_work = np.tril(a_work)

    a_op = apply_transpose(a_work, trans)
    return a_op @ x
