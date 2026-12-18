"""Hermitian rank-k update: C := alpha*A*A^H + beta*C or C := alpha*A^H*A + beta*C."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasTranspose, BlasUplo, BlasError, validate_matrix, validate_compatible,
    apply_transpose, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.herk",
    level=3,
    operation="herk",
    dtypes=("complex64", "complex128"),
    description="Hermitian rank-k update: C := alpha*A*A^H + beta*C, alpha,beta real",
    flags=("uplo", "transpose"),
)

def herk(
    alpha: float,
    a: np.ndarray,
    beta: float,
    c: np.ndarray,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
    uplo: BlasUplo = BlasUplo.UPPER,
) -> np.ndarray:
    """Compute C := alpha*A*A^H + beta*C (no trans) or C := alpha*A^H*A + beta*C (conj trans)."""
    validate_matrix(a, "A")
    validate_matrix(c, "C")
    validate_compatible(a, c, "A", "C")

    a_op = apply_transpose(a, trans)
    if trans == BlasTranspose.NO_TRANS:
        result = alpha * (a_op @ a_op.conj().T) + beta * c
    else:
        result = alpha * (a_op.conj().T @ a_op) + beta * c

    if uplo == BlasUplo.UPPER:
        return np.triu(result) + np.triu(result, 1).conj().T
    return np.tril(result) + np.tril(result, -1).conj().T
