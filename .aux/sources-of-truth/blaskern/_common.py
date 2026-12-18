"""Shared utilities for BLAS domainlet kernels.

Provides dtype dispatch, buffer validation, layout conversion, and
backend selection shared across all 40 BLAS kernels.
"""

from __future__ import annotations

import cmath
import math
from dataclasses import dataclass
from enum import Enum, auto
from typing import Any, Callable, Sequence, Union

import numpy as np


# ══════════════════════════════════════════════════════════════════════
#  Enumerations
# ══════════════════════════════════════════════════════════════════════

class BlasDtype(Enum):
    FLOAT32 = "float32"
    FLOAT64 = "float64"
    COMPLEX64 = "complex64"
    COMPLEX128 = "complex128"


class BlasLayout(Enum):
    ROW_MAJOR = "C"
    COL_MAJOR = "F"


class BlasTranspose(Enum):
    NO_TRANS = "N"
    TRANS = "T"
    CONJ_TRANS = "C"


class BlasUplo(Enum):
    UPPER = "U"
    LOWER = "L"


class BlasSide(Enum):
    LEFT = "L"
    RIGHT = "R"


class BlasDiag(Enum):
    NON_UNIT = "N"
    UNIT = "U"


class BlasOperation(Enum):
    DOT = auto()
    DOTU = auto()
    DOTC = auto()
    NRM2 = auto()
    ASUM = auto()
    IAMAX = auto()
    SWAP = auto()
    COPY = auto()
    AXPY = auto()
    SCAL = auto()
    ROT = auto()
    ROTG = auto()
    ROTM = auto()
    ROTMG = auto()
    GEMV = auto()
    GBMV = auto()
    SYMV = auto()
    HEMV = auto()
    TRMV = auto()
    TBMV = auto()
    TPMV = auto()
    TRSV = auto()
    TBSV = auto()
    TPSV = auto()
    GER = auto()
    GERU = auto()
    GERC = auto()
    SYR = auto()
    HER = auto()
    SYR2 = auto()
    HER2 = auto()
    GEMM = auto()
    SYMM = auto()
    HEMM = auto()
    SYRK = auto()
    HERK = auto()
    SYR2K = auto()
    HER2K = auto()
    TRMM = auto()
    TRSM = auto()


# ══════════════════════════════════════════════════════════════════════
#  Error type
# ══════════════════════════════════════════════════════════════════════

class BlasError(ValueError):
    """Raised when a BLAS kernel receives invalid input."""


# ══════════════════════════════════════════════════════════════════════
#  Dtype utilities
# ══════════════════════════════════════════════════════════════════════

_NP_DTYPE_MAP: dict[BlasDtype, np.dtype] = {
    BlasDtype.FLOAT32: np.dtype(np.float32),
    BlasDtype.FLOAT64: np.dtype(np.float64),
    BlasDtype.COMPLEX64: np.dtype(np.complex64),
    BlasDtype.COMPLEX128: np.dtype(np.complex128),
}

_BLAS_DTYPE_FROM_NP: dict[np.dtype, BlasDtype] = {
    np.dtype(np.float32): BlasDtype.FLOAT32,
    np.dtype(np.float64): BlasDtype.FLOAT64,
    np.dtype(np.complex64): BlasDtype.COMPLEX64,
    np.dtype(np.complex128): BlasDtype.COMPLEX128,
}

_REAL_DTYPES = (BlasDtype.FLOAT32, BlasDtype.FLOAT64)
_COMPLEX_DTYPES = (BlasDtype.COMPLEX64, BlasDtype.COMPLEX128)
_ALL_DTYPES = _REAL_DTYPES + _COMPLEX_DTYPES


def supported_dtypes() -> tuple[BlasDtype, ...]:
    return _ALL_DTYPES


def real_dtypes() -> tuple[BlasDtype, ...]:
    return _REAL_DTYPES


def complex_dtypes() -> tuple[BlasDtype, ...]:
    return _COMPLEX_DTYPES


def np_dtype(blas_dtype: BlasDtype) -> np.dtype:
    return _NP_DTYPE_MAP[blas_dtype]


def blas_dtype_from_array(arr: np.ndarray) -> BlasDtype:
    try:
        return _BLAS_DTYPE_FROM_NP[arr.dtype]
    except KeyError:
        raise BlasError(
            f"unsupported dtype {arr.dtype}; expected one of float32, float64, complex64, complex128"
        ) from None


def is_complex(dtype: BlasDtype) -> bool:
    return dtype in _COMPLEX_DTYPES


def is_real(dtype: BlasDtype) -> bool:
    return dtype in _REAL_DTYPES


def dispatch_dtype(
    dtype: BlasDtype,
    real_fn: Callable[..., Any],
    complex_fn: Callable[..., Any] | None = None,
) -> Callable[..., Any]:
    """Return the appropriate function for the given dtype."""
    if is_complex(dtype):
        if complex_fn is None:
            raise BlasError(f"operation not supported for complex dtype {dtype.value}")
        return complex_fn
    return real_fn


# ══════════════════════════════════════════════════════════════════════
#  Buffer validation
# ══════════════════════════════════════════════════════════════════════

def validate_vector(
    x: np.ndarray,
    name: str = "x",
    *,
    min_size: int = 1,
    dtype: BlasDtype | None = None,
) -> BlasDtype:
    """Validate that *x* is a 1-D array with optional dtype check."""
    if x.ndim != 1:
        raise BlasError(f"{name} must be a 1-D vector, got shape {x.shape}")
    if x.size < min_size:
        raise BlasError(f"{name} must have at least {min_size} element(s), got {x.size}")
    actual = blas_dtype_from_array(x)
    if dtype is not None and actual != dtype:
        raise BlasError(
            f"{name} has dtype {actual.value}, expected {dtype.value}"
        )
    return actual


def validate_matrix(
    a: np.ndarray,
    name: str = "A",
    *,
    min_rows: int = 1,
    min_cols: int = 1,
    dtype: BlasDtype | None = None,
) -> BlasDtype:
    """Validate that *a* is a 2-D array with optional dtype check."""
    if a.ndim != 2:
        raise BlasError(f"{name} must be a 2-D matrix, got shape {a.shape}")
    if a.shape[0] < min_rows:
        raise BlasError(f"{name} must have at least {min_rows} row(s), got {a.shape[0]}")
    if a.shape[1] < min_cols:
        raise BlasError(f"{name} must have at least {min_cols} column(s), got {a.shape[1]}")
    actual = blas_dtype_from_array(a)
    if dtype is not None and actual != dtype:
        raise BlasError(
            f"{name} has dtype {actual.value}, expected {dtype.value}"
        )
    return actual


def validate_compatible(
    a: np.ndarray,
    b: np.ndarray,
    name_a: str = "A",
    name_b: str = "B",
) -> BlasDtype:
    """Validate that two arrays have compatible dtypes."""
    dtype_a = blas_dtype_from_array(a)
    dtype_b = blas_dtype_from_array(b)
    if dtype_a != dtype_b:
        raise BlasError(
            f"{name_a} has dtype {dtype_a.value}, "
            f"{name_b} has dtype {dtype_b.value}; they must match"
        )
    return dtype_a


# ══════════════════════════════════════════════════════════════════════
#  Layout conversion
# ══════════════════════════════════════════════════════════════════════

def as_col_major(a: np.ndarray) -> np.ndarray:
    """Return a column-major (Fortran-order) copy of *a*."""
    if a.flags.f_contiguous:
        return a
    return np.asfortranarray(a)


def as_contiguous(a: np.ndarray) -> np.ndarray:
    """Return a C-contiguous copy of *a*."""
    if a.flags.c_contiguous:
        return a
    return np.ascontiguousarray(a)


def ensure_layout(a: np.ndarray, layout: BlasLayout) -> np.ndarray:
    """Return *a* in the requested memory layout."""
    if layout == BlasLayout.COL_MAJOR:
        return as_col_major(a)
    return as_contiguous(a)


# ══════════════════════════════════════════════════════════════════════
#  Triangular / band helpers
# ══════════════════════════════════════════════════════════════════════

def apply_uplo(a: np.ndarray, uplo: BlasUplo) -> np.ndarray:
    """Return a view of the specified triangle of *a*."""
    if uplo == BlasUplo.UPPER:
        return np.triu(a)
    return np.tril(a)


def apply_transpose(
    a: np.ndarray,
    trans: BlasTranspose,
) -> np.ndarray:
    """Return the appropriately transposed array."""
    if trans == BlasTranspose.NO_TRANS:
        return a
    if trans == BlasTranspose.TRANS:
        return a.T
    return a.conj().T


def apply_diag(a: np.ndarray, diag: BlasDiag) -> np.ndarray:
    """Handle unit-diagonal: return a copy with implicit unit diagonal."""
    if diag == BlasDiag.NON_UNIT:
        return a
    result = a.copy()
    np.fill_diagonal(result, 1.0)
    return result


def solve_triangular(
    a: np.ndarray,
    b: np.ndarray,
    uplo: BlasUplo,
    trans: BlasTranspose,
    diag: BlasDiag,
) -> np.ndarray:
    """Solve a triangular system Ax = b or A^T x = b or A^H x = b."""
    a_work = apply_diag(a, diag)
    lower = uplo == BlasUplo.LOWER
    if trans == BlasTranspose.NO_TRANS:
        if b.ndim == 1:
            x = np.linalg.solve(a_work, b)
        else:
            x = np.linalg.solve(a_work, b)
    elif trans == BlasTranspose.TRANS:
        if b.ndim == 1:
            x = np.linalg.solve(a_work.T, b)
        else:
            x = np.linalg.solve(a_work.T, b)
    else:
        if b.ndim == 1:
            x = np.linalg.solve(a_work.conj().T, b)
        else:
            x = np.linalg.solve(a_work.conj().T, b)
    return x


# ══════════════════════════════════════════════════════════════════════
#  Complex absolute value (BLAS convention: |Re| + |Im|)
# ══════════════════════════════════════════════════════════════════════

def blas_abs(x: complex) -> float:
    """BLAS-style absolute value: |Re(x)| + |Im(x)| for complex."""
    return abs(x.real) + abs(x.imag)


def blas_abs_array(x: np.ndarray) -> np.ndarray:
    """BLAS-style absolute values over an array."""
    if np.issubdtype(x.dtype, np.floating):
        return np.abs(x)
    return np.abs(x.real) + np.abs(x.imag)


# ══════════════════════════════════════════════════════════════════════
#  Kernel descriptor contract
# ══════════════════════════════════════════════════════════════════════

def kernel_contract(
    name: str,
    level: int,
    operation: str,
    dtypes: tuple[str, ...],
    description: str,
    flags: tuple[str, ...] = (),
    mutable: bool = False,
) -> dict[str, Any]:
    """Return a stable discovery contract for a BLAS kernel."""
    return {
        "name": name,
        "family": "blas",
        "level": level,
        "operation": operation,
        "supported_dtypes": list(dtypes),
        "flags": list(flags),
        "mutable": mutable,
        "storage_format": "dense",
        "strides": "contiguous",
        "description": description,
    }


# ══════════════════════════════════════════════════════════════════════
#  Givens rotation helpers
# ══════════════════════════════════════════════════════════════════════

def givens_params(a: float, b: float) -> tuple[float, float, float]:
    """Compute Givens rotation parameters (c, s, r) such that:

        [ c  s] [a] = [r]
        [-s  c] [b]   [0]
    """
    if b == 0.0:
        if a == 0.0:
            return 1.0, 0.0, 0.0
        return 1.0, 0.0, a
    if abs(b) > abs(a):
        tau = a / b
        s = 1.0 / math.sqrt(1.0 + tau * tau)
        c = s * tau
        r = b / s
    else:
        tau = b / a
        c = 1.0 / math.sqrt(1.0 + tau * tau)
        s = c * tau
        r = a / c
    return c, s, r


def givens_params_complex(
    a: complex, b: complex
) -> tuple[complex, float, complex]:
    """Compute complex Givens rotation parameters."""
    if b == 0j:
        if a == 0j:
            return 1.0 + 0j, 0.0, 0j
        return 1.0 + 0j, 0.0, a
    if abs(b) > abs(a):
        tau = a / b
        abs_tau = abs(tau)
        s = 1.0 / math.sqrt(1.0 + abs_tau * abs_tau)
        c = s * tau
        r = b / s
    else:
        tau = b / a
        abs_tau = abs(tau)
        c = 1.0 / math.sqrt(1.0 + abs_tau * abs_tau)
        s = c * abs_tau
        r = a / c
    return c, s, r


def modified_givens_params(
    d1: float, d2: float, x1: float, y1: float
) -> tuple[float, float, float, float]:
    """Construct modified Givens transformation parameters.

    Returns (param, flag, h11, h21) where param is a packed
    representation of the transformation matrix.
    """
    if d1 == 0.0:
        return -1.0, 0.0, 0.0, 0.0
    p1 = d1 * x1
    p2 = d2 * y1
    if abs(p1) > abs(p2):
        h21 = -y1 / x1
        h12 = p2 / p1
        u = 1.0 - h12 * h21
        if u <= 0.0:
            return -1.0, 0.0, 0.0, 0.0
        d1_scaled = d1 / u
        d2_scaled = d2 / u
        return d1_scaled, -1.0, h21, h12
    if p2 == 0.0:
        return -1.0, 0.0, 0.0, 0.0
    h11 = -x1 / y1
    h12 = p1 / p2
    u = 1.0 - h11 * h12
    if u <= 0.0:
        return -1.0, 0.0, 0.0, 0.0
    d1_scaled = d1 / u
    d2_scaled = d2 / u
    return d2_scaled, 0.0, h11, h12


# ══════════════════════════════════════════════════════════════════════
#  Band storage helpers
# ══════════════════════════════════════════════════════════════════════

def band_to_dense(
    ab: np.ndarray, kl: int, ku: int, n: int, layout: BlasLayout = BlasLayout.COL_MAJOR
) -> np.ndarray:
    """Convert band storage to a dense n×n matrix."""
    a = np.zeros((n, n), dtype=ab.dtype)
    if layout == BlasLayout.COL_MAJOR:
        for j in range(n):
            for i in range(max(0, j - ku), min(n, j + kl + 1)):
                row_in_ab = kl + ku + i - j
                a[i, j] = ab[row_in_ab, j]
    else:
        for i in range(n):
            for j in range(max(0, i - kl), min(n, i + ku + 1)):
                col_in_ab = ku + j - i
                a[i, j] = ab[i, col_in_ab]
    return a


def dense_to_band_packed(a: np.ndarray, uplo: BlasUplo) -> np.ndarray:
    """Convert a dense symmetric/Hermitian matrix to packed band storage."""
    n = a.shape[0]
    ap = np.zeros((n * (n + 1)) // 2, dtype=a.dtype)
    if uplo == BlasUplo.UPPER:
        k = 0
        for j in range(n):
            for i in range(j + 1):
                ap[k] = a[i, j]
                k += 1
    else:
        k = 0
        for j in range(n):
            for i in range(j, n):
                ap[k] = a[i, j]
                k += 1
    return ap
