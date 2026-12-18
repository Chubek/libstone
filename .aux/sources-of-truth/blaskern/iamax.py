"""Index of the element with maximum BLAS absolute value."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, validate_vector, blas_abs_array, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.iamax",
    level=1,
    operation="iamax",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Index of element with maximum BLAS absolute value (1-based)",
)

def iamax(x: np.ndarray) -> int:
    """Return the 1-based index of the element with maximum BLAS absolute value."""
    validate_vector(x, "x")
    if x.size == 0:
        return 0
    abs_vals = blas_abs_array(x)
    return int(np.argmax(abs_vals)) + 1
