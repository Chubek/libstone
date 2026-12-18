"""General matrix multiplication: C := alpha * op(A) * op(B) + beta * C."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasTranspose, BlasError, blas_dtype_from_array,
    validate_matrix, validate_compatible, apply_transpose, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.gemm",
    level=3,
    operation="gemm",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="General matrix multiplication: C := alpha * op(A) * op(B) + beta * C",
    flags=("transpose_a", "transpose_b"),
)

def gemm(
    alpha: float | complex,
    a: np.ndarray,
    b: np.ndarray,
    beta: float | complex,
    c: np.ndarray,
    trans_a: BlasTranspose = BlasTranspose.NO_TRANS,
    trans_b: BlasTranspose = BlasTranspose.NO_TRANS,
) -> np.ndarray:
    """Compute C := alpha * op(A) * op(B) + beta * C."""
    validate_matrix(a, "A")
    validate_matrix(b, "B")
    validate_matrix(c, "C")
    validate_compatible(a, b, "A", "B")
    validate_compatible(b, c, "B", "C")

    a_op = apply_transpose(a, trans_a)
    b_op = apply_transpose(b, trans_b)
    m, k_a = a_op.shape
    k_b, n = b_op.shape
    if k_a != k_b:
        raise BlasError(f"op(A) has {k_a} columns, op(B) has {k_b} rows; they must match")
    if c.shape[0] != m or c.shape[1] != n:
        raise BlasError(f"C shape {c.shape} must match op(A) rows ({m}) x op(B) cols ({n})")

    return alpha * (a_op @ b_op) + beta * c
