"""Euclidean vector norm using stable scaled accumulation."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, BlasError, validate_vector, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.nrm2",
    level=1,
    operation="nrm2",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Euclidean vector norm (2-norm) with stable scaled accumulation",
)

def nrm2(x: np.ndarray) -> float:
    """Compute the Euclidean norm of *x* using stable scaled accumulation."""
    validate_vector(x, "x")
    if x.size == 0:
        return 0.0
    scale = 0.0
    ssq = 1.0
    for val in x.flat:
        abs_val = abs(val)
        if abs_val != 0.0:
            if scale < abs_val:
                ratio = scale / abs_val
                ssq = 1.0 + ssq * ratio * ratio
                scale = abs_val
            else:
                ratio = abs_val / scale
                ssq = ssq + ratio * ratio
    return float(scale * np.sqrt(ssq))
