"""ILKERN — composable intermediate-language micro-kernels.

ILKERN does not define one intermediate representation.  It supplies small,
composable operations over a uniform JSON module shape.  Those operations can
be sequenced into OOP, HIL/MIR/LIR, LLVM-like, MLIR-like, or QBE-like ILs by
combining :mod:`domainlet.fekern`, :mod:`domainlet.langsys`, and
:mod:`domainlet.bekern` kernels behind explicit ILKERN contracts.
"""

from ._kernelkit import IlkernInputError, IlkernKernel, make_kernel, parse_kernel_argv

__all__ = [
    "IlkernInputError",
    "IlkernKernel",
    "make_kernel",
    "parse_kernel_argv",
]
