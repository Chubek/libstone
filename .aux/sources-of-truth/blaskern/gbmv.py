"""General band-matrix-vector multiplication using band storage."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasTranspose, BlasLayout, BlasError,
    validate_vector, validate_matrix, validate_compatible,
    apply_transpose, band_to_dense, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.gbmv",
    level=2,
    operation="gbmv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="General band-matrix-vector multiplication: y := alpha * op(A) * x + beta * y",
    flags=("transpose", "kl", "ku"),
)

def gbmv(
    alpha: float | complex,
    ab: np.ndarray,
    x: np.ndarray,
    beta: float | complex,
    y: np.ndarray,
    kl: int,
    ku: int,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    layout: BlasLayout = BlasLayout.COL_MAJOR,
) -> np.ndarray:
    """Compute y := alpha * op(A) * x + beta * y for a band matrix in band storage."""
    validate_matrix(ab, "ab")
    validate_vector(x, "x")
    validate_vector(y, "y")
    validate_compatible(ab, x, "ab", "x")
    validate_compatible(x, y, "x", "y")

    n = y.size
    a_dense = band_to_dense(ab, kl, ku, n, layout)
    a_op = apply_transpose(a_dense, trans)
    m, cols = a_op.shape
    if x.size != cols:
        raise BlasError(f"op(A) has {cols} columns, x has size {x.size}")
    if y.size != m:
        raise BlasError(f"op(A) has {m} rows, y has size {y.size}")

    return alpha * (a_op @ x) + beta * y
