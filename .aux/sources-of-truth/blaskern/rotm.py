"""Apply a modified Givens transformation to paired real-vector elements."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, BlasError, validate_vector, validate_compatible, kernel_contract

ADVERTISEMENT = kernel_contract(
    name="blaskern.rotm",
    level=1,
    operation="rotm",
    dtypes=("float32", "float64"),
    description="Apply a modified Givens transformation to paired vector elements",
)

def rotm(
    x: np.ndarray,
    y: np.ndarray,
    param: np.ndarray,
) -> tuple[np.ndarray, np.ndarray]:
    """Apply a modified Givens transformation.

    *param* is a 5-element array: [flag, h11, h21, h12, h22].
    """
    validate_vector(x, "x")
    validate_vector(y, "y", min_size=x.size)
    validate_compatible(x, y, "x", "y")
    if param.size != 5:
        raise BlasError(f"param must have 5 elements, got {param.size}")
    if x.size != y.size:
        raise BlasError(f"x and y must have the same size, got {x.size} and {y.size}")

    flag = param[0]
    if flag == -1.0:
        return x.copy(), y.copy()

    h11 = param[1]
    h21 = param[2]
    h12 = param[3]
    h22 = param[4]

    if flag == 0.0:
        h22 = 1.0
        h12 = 0.0
    elif flag == 1.0:
        h11 = 1.0
        h22 = 1.0
    elif flag == -2.0:
        return x.copy(), y.copy()

    x_new = h11 * x + h12 * y
    y_new = h21 * x + h22 * y
    return x_new, y_new
