"""Bekern architecture kernels and canonical target descriptions."""

from __future__ import annotations

from enum import IntEnum
import os
from pathlib import Path
from typing import Any, TYPE_CHECKING

if TYPE_CHECKING:
    from domsleigh import Architecture as SleighArchitecture
    from domsleigh import ProcessorBundle, ProcessorControlPlaneSpec, ProcessorDataPlaneSpec, RequestResult
else:
    SleighArchitecture = Any
    ProcessorBundle = Any
    ProcessorControlPlaneSpec = Any
    ProcessorDataPlaneSpec = Any
    RequestResult = Any

from ._arch_specs import (
    ARCH_SPECS,
    get_arch_spec,
    list_architectures,
    sleigh_candidate_roots,
)


def _capstone_arch(name: str, fallback: int) -> int:
    try:
        import capstone
    except ModuleNotFoundError:
        return fallback
    return int(getattr(capstone, name, fallback))


def _domsleigh_dependency_error() -> ModuleNotFoundError:
    return ModuleNotFoundError(
        "domsleigh is required for SLEIGH architecture discovery/loading; "
        "install domsleigh or avoid SLEIGH-specific APIs"
    )


class Architecture(IntEnum):
    """Architectures supported by Capstone 5."""

    ARM = _capstone_arch("CS_ARCH_ARM", 0)
    ARM64 = _capstone_arch("CS_ARCH_ARM64", 1)
    AARCH64 = _capstone_arch("CS_ARCH_ARM64", 1)
    MIPS = _capstone_arch("CS_ARCH_MIPS", 2)
    X86 = _capstone_arch("CS_ARCH_X86", 3)
    PPC = _capstone_arch("CS_ARCH_PPC", 4)
    SPARC = _capstone_arch("CS_ARCH_SPARC", 5)
    SYSZ = _capstone_arch("CS_ARCH_SYSZ", 6)
    SYSTEMZ = _capstone_arch("CS_ARCH_SYSZ", 6)
    XCORE = _capstone_arch("CS_ARCH_XCORE", 7)
    M68K = _capstone_arch("CS_ARCH_M68K", 8)
    TMS320C64X = _capstone_arch("CS_ARCH_TMS320C64X", 9)
    M680X = _capstone_arch("CS_ARCH_M680X", 10)
    EVM = _capstone_arch("CS_ARCH_EVM", 11)
    MOS65XX = _capstone_arch("CS_ARCH_MOS65XX", 12)
    WASM = _capstone_arch("CS_ARCH_WASM", 13)
    BPF = _capstone_arch("CS_ARCH_BPF", 14)
    RISCV = _capstone_arch("CS_ARCH_RISCV", 15)
    SH = _capstone_arch("CS_ARCH_SH", 16)
    TRICORE = _capstone_arch("CS_ARCH_TRICORE", 17)

    @classmethod
    def from_name(cls, name: str) -> "Architecture":
        """Resolve a Capstone architecture name, including common aliases."""
        key = name.lower().replace("-", "").replace("_", "")
        aliases = {
            "aarch64": cls.ARM64, "arm64": cls.ARM64, "armv8": cls.ARM64,
            "arm": cls.ARM, "armv7": cls.ARM, "thumb": cls.ARM, "thumb2": cls.ARM,
            "x8664": cls.X86, "amd64": cls.X86, "x86": cls.X86,
            "i386": cls.X86, "i686": cls.X86, "ia32": cls.X86,
            "riscv": cls.RISCV, "riscv32": cls.RISCV, "riscv64": cls.RISCV, "rv64": cls.RISCV,
            "ebpf": cls.BPF, "bpf": cls.BPF, "powerpc": cls.PPC, "powerpc64": cls.PPC,
            "ppc": cls.PPC, "ppc64": cls.PPC, "ppcle": cls.PPC,
            "sparc": cls.SPARC, "sparc64": cls.SPARC, "sparcv9": cls.SPARC,
            "superh": cls.SH, "sh": cls.SH,
            "systemz": cls.SYSTEMZ, "sysz": cls.SYSTEMZ, "s390": cls.SYSTEMZ,
            "s390x": cls.SYSTEMZ, "zarch": cls.SYSTEMZ,
            "mips": cls.MIPS, "mips32": cls.MIPS, "mips64": cls.MIPS, "mipsel": cls.MIPS,
            "wasm": cls.WASM, "wasm32": cls.WASM, "wasm64": cls.WASM,
            "m68k": cls.M68K, "m68000": cls.M68K, "coldfire": cls.M68K,
            "tricore": cls.TRICORE, "xcore": cls.XCORE,
        }
        if key in aliases:
            return aliases[key]
        for member in cls:
            if member.name.lower().replace("_", "") == key:
                return member
        raise ValueError(f"unknown Capstone/SLEIGH architecture: {name}")


def sleigh_library_root(root: str | os.PathLike[str] | None = None) -> Path:
    """Return the configured SLEIGH library, preferring ``$SLEIGH_LIB``.

    Falls back to the first existing candidate root (see
    :func:`_arch_specs.sleigh_candidate_roots`), which covers both the legacy
    ``devtools/archspec/sleighlib`` layout and the bundled ``Ghidra-CPU`` tree.
    """
    if root is not None:
        return Path(root)
    candidates = sleigh_candidate_roots()
    for candidate in candidates:
        if candidate.exists():
            return candidate
    return candidates[0]


def list_sleigh_architectures(
    root: str | os.PathLike[str] | None = None,
) -> tuple[Any, ...]:
    """List all architecture variants discovered from the SLEIGH library."""
    try:
        from domsleigh import discover_architectures
    except ModuleNotFoundError as exc:
        raise _domsleigh_dependency_error() from exc
    return tuple(discover_architectures(sleigh_library_root(root)))


def _descriptor_matches(descriptor: Any, name: str) -> bool:
    requested = name.lower()
    family = str(getattr(descriptor, "family", "")).lower()
    variant = str(getattr(descriptor, "name", "")).lower()
    aliases = {
        variant,
        family,
        f"{family}:{variant}",
        f"{family}/{variant}",
    }
    return requested in aliases


def _descriptor_processor_root(descriptor: Any) -> Path:
    sources = list(getattr(descriptor, "slaspec", ())) or list(getattr(descriptor, "pspec", ()))
    if not sources:
        raise FileNotFoundError(f"SLEIGH descriptor has no sources: {descriptor!r}")
    language_dir = Path(sources[0]).parent
    if language_dir.name == "languages" and language_dir.parent.name == "data":
        return language_dir.parent.parent
    return language_dir


def _resolve_sleigh_descriptor(name: str, root: str | os.PathLike[str] | None = None) -> tuple[Any, Path]:
    try:
        from domsleigh import discover_architectures
    except ModuleNotFoundError as exc:
        raise _domsleigh_dependency_error() from exc
    base = sleigh_library_root(root)
    for descriptor in discover_architectures(base):
        if _descriptor_matches(descriptor, name):
            return descriptor, base
    raise KeyError(f"SLEIGH architecture not found: {name}")


def load_sleigh_architecture(
    name: str,
    root: str | os.PathLike[str] | None = None,
) -> SleighArchitecture:
    """Load a named SLEIGH architecture variant into a Pydantic model."""
    try:
        from domsleigh import load_architecture
    except ModuleNotFoundError as exc:
        raise _domsleigh_dependency_error() from exc
    descriptor, base = _resolve_sleigh_descriptor(name, root)
    source = descriptor.slaspec[0] if descriptor.slaspec else descriptor.pspec[0]
    return load_architecture(
        source,
        name=descriptor.name,
        include_paths=[base, Path(source).parent],
    )


def load_sleigh_processor(
    name: str,
    root: str | os.PathLike[str] | None = None,
    *,
    rich: bool = True,
    strict: bool = False,
) -> ProcessorBundle:
    """Load a SLEIGH processor bundle with control/data-plane helpers."""
    try:
        from domsleigh import load_processor
    except ModuleNotFoundError as exc:
        raise _domsleigh_dependency_error() from exc
    descriptor, _base = _resolve_sleigh_descriptor(name, root)
    return load_processor(
        _descriptor_processor_root(descriptor),
        variant=descriptor.name,
        rich=rich,
        strict=strict,
    )


def load_sleigh_control_plane(
    name: str,
    root: str | os.PathLike[str] | None = None,
    *,
    strict: bool = False,
) -> ProcessorControlPlaneSpec:
    """Return the DomSLEIGH processor-control-plane spec (PCPS)."""
    return load_sleigh_processor(name, root, rich=False, strict=strict).control_plane()


def load_sleigh_data_plane(
    name: str,
    root: str | os.PathLike[str] | None = None,
    *,
    strict: bool = False,
) -> ProcessorDataPlaneSpec:
    """Return the DomSLEIGH processor-data-plane spec (PDPS)."""
    return load_sleigh_processor(name, root, rich=True, strict=strict).data_plane()


def request_sleigh_items(
    name: str,
    items: tuple[str, ...] | list[str] | None = None,
    root: str | os.PathLike[str] | None = None,
    *,
    output_format: str = "json",
    strict: bool = False,
) -> RequestResult:
    """Run a DomSLEIGH consumer request against a discovered processor."""
    try:
        from domsleigh import RequestBuilder
    except ModuleNotFoundError as exc:
        raise _domsleigh_dependency_error() from exc
    descriptor, _base = _resolve_sleigh_descriptor(name, root)
    builder = RequestBuilder(_descriptor_processor_root(descriptor), variant=descriptor.name)
    builder.set_output_format(output_format)
    builder.set_strict(strict)
    for item in items or ("pcps", "pdps"):
        builder.add_output_item(item)
    return builder.run()


__all__ = [
    "ARCH_SPECS",
    "Architecture",
    "SleighArchitecture",
    "get_arch_spec",
    "list_architectures",
    "list_sleigh_architectures",
    "load_sleigh_architecture",
    "load_sleigh_control_plane",
    "load_sleigh_data_plane",
    "load_sleigh_processor",
    "request_sleigh_items",
    "sleigh_candidate_roots",
    "sleigh_library_root",
]
