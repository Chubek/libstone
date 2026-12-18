"""General matrix-vector multiplication: y := alpha * op(A) * x + beta * y."""

from __future__ import annotations
import numpy as np
from ._common import (
    BlasDtype, BlasTranspose, BlasError, blas_dtype_from_array,
    validate_vector, validate_matrix, validate_compatible, apply_transpose, kernel_contract,
)

ADVERTISEMENT = kernel_contract(
    name="blaskern.gemv",
    level=2,
    operation="gemv",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="General matrix-vector multiplication: y := alpha * op(A) * x + beta * y",
    flags=("transpose",),
)

def gemv(
    alpha: float | complex,
    a: np.ndarray,
    x: np.ndarray,
    beta: float | complex,
    y: np.ndarray,
    trans: BlasTranspose = BlasTranspose.NO_TRANS,
) -> np.ndarray:
    """Compute y := alpha * op(A) * x + beta * y."""
    dtype = validate_matrix(a, "A")
    validate_vector(x, "x")
    validate_vector(y, "y")
    validate_compatible(a, x, "A", "x")
    validate_compatible(x, y, "x", "y")

    a_op = apply_transpose(a, trans)
    m, n = a_op.shape
    if x.size != n:
        raise BlasError(f"op(A) is {m}x{n}, x has size {x.size}, expected {n}")
    if y.size != m:
        raise BlasError(f"op(A) is {m}x{n}, y has size {y.size}, expected {m}")

    return alpha * (a_op @ x) + beta * y
