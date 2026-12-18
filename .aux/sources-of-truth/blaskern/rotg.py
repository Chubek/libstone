"""Construct the parameters of a Givens plane rotation."""

from __future__ import annotations
import numpy as np
from ._common import BlasDtype, kernel_contract, givens_params_complex

ADVERTISEMENT = kernel_contract(
    name="blaskern.rotg",
    level=1,
    operation="rotg",
    dtypes=("float32", "float64", "complex64", "complex128"),
    description="Construct Givens rotation parameters (c, s, r)",
)

def rotg(a: float | complex, b: float | complex) -> tuple[float | complex, float, float | complex]:
    """Construct Givens rotation parameters.

    Returns (c, s, r) such that [c s; -s c]^T [a; b] = [r; 0].
    For complex inputs, c is complex and s is real.
    """
    if isinstance(a, complex) or isinstance(b, complex):
        c, s, r = givens_params_complex(complex(a), complex(b))
        return c, s, r
    from ._common import givens_params
    c, s, r = givens_params(float(a), float(b))
    return c, s, r
