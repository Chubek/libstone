"""Resolve and execute public Bekern kernels by name."""

from __future__ import annotations

from importlib import import_module
import re
from typing import Any, Mapping

from ._kernelkit import BekernKernel

_KERNEL_NAME = re.compile(
    r"(?:domainlet\.)?"
    r"(bekern\.(?:arch|codegen|isel|layout|peephole|regalloc|schedule)\.[a-z][a-z0-9_]*)"
)
_HELPER_MODULES = frozenset({"bekern.arch.coverage", "bekern.isel.universal"})
# A few kernels advertise a name that differs from their module filename.
_MODULE_NAMES = {
    "bekern.peephole.copy_propagation": "bekern.peephole.copy_propagation_mir",
    "bekern.peephole.optimizer": "bekern.peephole.peephole_optimizer",
    "bekern.regalloc.pbqp": "bekern.regalloc.pbqp_alloc",
}


def find_kernel(name: str) -> BekernKernel | None:
    """Return a kernel by its canonical or legacy name, or ``None`` if unknown."""
    match = _KERNEL_NAME.fullmatch(name)
    if match is None:
        return None

    public_module_name = _MODULE_NAMES.get(match[1], match[1])
    if public_module_name in _HELPER_MODULES:
        return None

    module_name = f"{__package__}.{public_module_name.removeprefix('bekern.')}"
    try:
        module = import_module(module_name)
    except ModuleNotFoundError as exc:
        if exc.name == module_name:
            return None
        raise

    kernel = getattr(module, "KERNEL", None)
    if (
        isinstance(kernel, BekernKernel)
        and _MODULE_NAMES.get(kernel.name, kernel.name) == public_module_name
    ):
        return kernel
    return None


def run(
    name: str,
    payload: Mapping[str, Any] | None = None,
    **options: Any,
) -> dict[str, Any]:
    """Execute a named kernel, raising ``KeyError`` if the name is unknown."""
    kernel = find_kernel(name)
    if kernel is None:
        raise KeyError(f"unknown Bekern kernel: {name!r}")
    return kernel.run(payload, **options)
