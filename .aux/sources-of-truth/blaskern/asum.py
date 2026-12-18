"""Sum of absolute values; for complex, sum of |Re| + |Im|."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, validate_vector, blas_abs_array, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.asum",
    level=1,
    operation="asum",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Sum of absolute values (BLAS convention: |Re| + |Im| for complex)",
)

def asum(x: np.ndarray) -> float:
    """Sum of absolute values using BLAS convention."""
    validate_vector(x, "x")
    return float(np.sum(blas_abs_array(x)))
