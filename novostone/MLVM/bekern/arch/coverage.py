"""Inventory architecture kernels by backend responsibility.

This is a source inventory, not a claim that every ISA instruction is encoded.
It deliberately does not import individual kernels or optional native dependencies.
"""

from __future__ import annotations

from pathlib import Path

from ._arch_specs import ARCH_FAMILY_SUFFIXES, arch_stem


LAYERS = ("abi", "encoding", "binformat", "compute", "extension")
_BASE_SUFFIXES = {"_abi": "abi", "_encoding": "encoding",
                  "_binformat": "binformat", "_compute": "compute"}


def kernel_layers() -> dict[str, dict[str, tuple[str, ...]]]:
    """Return architecture -> layer -> sorted module names for shipped kernels."""
    inventory: dict[str, dict[str, list[str]]] = {}
    for source in Path(__file__).parent.glob("*.py"):
        stem = source.stem
        if stem.startswith("_") or stem in {"coverage", "__init__"}:
            continue
        suffix = next((part for part in ARCH_FAMILY_SUFFIXES if stem.endswith(part)), None)
        if suffix is None:
            continue
        arch = arch_stem(stem)
        layer = _BASE_SUFFIXES.get(suffix, "extension")
        inventory.setdefault(arch, {}).setdefault(layer, []).append(stem)
    return {
        arch: {layer: tuple(sorted(modules)) for layer, modules in sorted(groups.items())}
        for arch, groups in sorted(inventory.items())
    }


def missing_layers(architecture: str, required: tuple[str, ...] = ("abi", "encoding", "binformat")) -> tuple[str, ...]:
    """Report missing base kernel families for a named architecture."""
    if any(layer not in LAYERS for layer in required):
        raise ValueError("required contains an unknown backend layer")
    return tuple(layer for layer in required if layer not in kernel_layers().get(architecture, {}))
