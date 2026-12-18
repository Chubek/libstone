"""BLAS domainlet kernels — Level 1, 2, and 3 operations.

Each kernel implements a single BLAS operation with dtype dispatch,
buffer validation, and layout conversion.  The bindlet layer
(blaskern_bindlets) provides a unified interface for the C++ Domfix
engine.
"""

from ._common import (
    BlasDtype,
    BlasLayout,
    BlasSide,
    BlasTranspose,
    BlasUplo,
    BlasDiag,
    BlasOperation,
    BlasError,
    validate_vector,
    validate_matrix,
    validate_compatible,
    dispatch_dtype,
    supported_dtypes,
)

__all__ = [
    "BlasDtype",
    "BlasLayout",
    "BlasSide",
    "BlasTranspose",
    "BlasUplo",
    "BlasDiag",
    "BlasOperation",
    "BlasError",
    "validate_vector",
    "validate_matrix",
    "validate_compatible",
    "dispatch_dtype",
    "supported_dtypes",
]
