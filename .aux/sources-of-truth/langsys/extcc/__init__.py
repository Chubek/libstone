"""Extensible compiler kernels: Polyglot/Xoc-style compiler extension infrastructure.

These domainlets model the core building blocks of extensible compilers — systems
where syntax, semantics, and code generation are composed from orthogonal language
extensions rather than baked into a monolithic pipeline.
"""

from __future__ import annotations

__all__ = [
    "XST_KERNEL",
    "XPG_KERNEL",
    "XTR_KERNEL",
    "XCG_KERNEL",
    "XWEAVE_KERNEL",
    "XEXT_KERNEL",
    "XSEM_KERNEL",
    "XPHASE_KERNEL",
]

from domainlet.langsys.extcc.xst import KERNEL as XST_KERNEL
from domainlet.langsys.extcc.xpg import KERNEL as XPG_KERNEL
from domainlet.langsys.extcc.xtr import KERNEL as XTR_KERNEL
from domainlet.langsys.extcc.xcg import KERNEL as XCG_KERNEL
from domainlet.langsys.extcc.xweave import KERNEL as XWEAVE_KERNEL
from domainlet.langsys.extcc.xext import KERNEL as XEXT_KERNEL
from domainlet.langsys.extcc.xsem import KERNEL as XSEM_KERNEL
from domainlet.langsys.extcc.xphase import KERNEL as XPHASE_KERNEL

_extcc_kernels = (
    XST_KERNEL,
    XPG_KERNEL,
    XTR_KERNEL,
    XCG_KERNEL,
    XWEAVE_KERNEL,
    XEXT_KERNEL,
    XSEM_KERNEL,
    XPHASE_KERNEL,
)
