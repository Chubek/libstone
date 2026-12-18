"""Symmetric rank-2k update: C := alpha*A*B^T + alpha*B*A^T + beta*C."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasTranspose, BlasUplo, BlasError, validate_matrix, validate_compatible,
    apply_transpose, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.syr2k",
    level=3,
    operation="syr2k",
    dtypes=("float32", "float64"),
    description="Symmetric rank-2k update: C := alpha*A*B^T + alpha*B*A^T + beta*C",
    flags=("uplo", "transpose"),
)

def syr2k(
    alpha: float,
    a: np.ndarray,
    b: np.ndarray,
    beta: float,
    c: np.ndarray,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    uplo: BlasUplo = BlasUplo.UPPER,
) -> np.ndarray:
    """Compute C := alpha*A*B^T + alpha*B*A^T + beta*C."""
    validate_matrix(a, "A")
    validate_matrix(b, "B")
    validate_matrix(c, "C")
    validate_compatible(a, b, "A", "B")
    validate_compatible(b, c, "B", "C")

    a_op = apply_transpose(a, trans)
    b_op = apply_transpose(b, trans)

    if trans == BlasTranspose.NO_TRANS:
        result = alpha * (a_op @ b_op.T) + alpha * (b_op @ a_op.T) + beta * c
    else:
        result = alpha * (a_op.T @ b_op) + alpha * (b_op.T @ a_op) + beta * c

    if uplo == BlasUplo.UPPER:
        return np.triu(result) + np.triu(result, 1).T
    return np.tril(result) + np.tril(result, -1).T
