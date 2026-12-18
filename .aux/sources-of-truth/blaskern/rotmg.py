"""Construct the parameters of a modified Givens transformation."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, BlasError, kernel_contract, modified_givens_params

ADVERTISEMENT = kernel_contract(
    name="blaskern.rotmg",
    level=1,
    operation="rotmg",
    dtypes=("float32", "float64"),
    description="Construct modified Givens transformation parameters",
)

def rotmg(
    d1: float, d2: float, x1: float, y1: float
) -> tuple[np.ndarray, float, float]:
    """Construct modified Givens transformation parameters.

    Returns (param, d1_out, d2_out) where param is a 5-element array.
    """
    param, flag, h11, h21 = modified_givens_params(d1, d2, x1, y1)
    if param == -1.0:
        param_arr = np.array([-1.0, 0.0, 0.0, 0.0, 0.0], dtype=np.float64)
        return param_arr, d1, d2
    if flag == 0.0:
        param_arr = np.array([0.0, h11, h21, 0.0, 1.0], dtype=np.float64)
    else:
        param_arr = np.array([1.0, 1.0, h21, 0.0, 1.0], dtype=np.float64)
    return param_arr, param, param
