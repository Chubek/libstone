"""High-level DomSLEIGH processor loading facade."""
from __future__ import annotations

from dataclasses import dataclass
from enum import Enum
from pathlib import Path
from typing import Any

from .cspec import parse_cspec
from .pcp import ProcessorControlPlaneSpec
from .pdp import ProcessorDataPlaneSpec
from .pipeline import Architecture
from .pspec import parse_pspec
from .richspec import RichSpec, load_richspec
from .slaspec import parse_slaspec


class Processors(str, Enum):
    AARCH64 = "AARCH64"
    ARM = "ARM"
    BPF = "BPF"
    X86 = "x86"
    RISCV = "RISCV"
    MIPS = "MIPS"
    PPC = "PowerPC"
    TOY = "Toy"
    Z80 = "Z80"
    AVR = "Atmel"
    SUPERH = "SuperH"


class Formats(str, Enum):
    DICT = "dict"
    JSON = "json"
    YAML = "yaml"
    PCPS = "pcps"
    PDPS = "pdps"


class Items(str, Enum):
    ISA = "isa"
    REGISTER_SET = "register_set"
    REGISTERS = "registers"
    OPCODES = "opcodes"
    OPCODE = "opcode"
    MNEMONIC = "mnemonic"
    MNEMONICS = "mnemonics"
    SEMANTICS = "semantics"
    TOKENS = "tokens"
    SPACES = "spaces"
    CONTEXTS = "contexts"
    CONSTRUCTORS = "constructors"
    MACROS = "macros"
    PCPS = "pcps"
    PDPS = "pdps"
    PSPEC = "pspec"
    CSPEC = "cspec"
    SLASPEC = "slaspec"


@dataclass
class ProcessorBundle:
    architecture: Architecture
    root: Path
    language_dir: Path
    richspec: RichSpec | None = None

    def control_plane(self) -> ProcessorControlPlaneSpec:
        return ProcessorControlPlaneSpec.from_architecture(self.architecture)

    def data_plane(self) -> ProcessorDataPlaneSpec:
        return ProcessorDataPlaneSpec.from_architecture(self.architecture, richspec=self.richspec)

    def to_dict(self) -> dict[str, Any]:
        return {
            "architecture": self.architecture.to_dict(),
            "control_plane": self.control_plane().to_dict(),
            "data_plane": self.data_plane().to_dict() if self.richspec is not None else None,
        }


def bank_root() -> Path:
    package_root = Path(__file__).resolve().parents[2]
    return package_root / "bank"


def processor_family(value: Processors | str) -> str:
    if isinstance(value, Processors):
        return value.value
    text = str(value)
    try:
        return Processors[text.upper()].value
    except KeyError:
        return text


def processor_path(value: Processors | str | Path) -> Path:
    path = Path(value) if isinstance(value, Path) or (isinstance(value, str) and any(sep in value for sep in ("/", "\\"))) else None
    if path is not None and path.exists():
        return path
    family = processor_family(value)
    candidate = bank_root() / family
    if candidate.exists():
        return candidate
    lowered = family.lower()
    for item in bank_root().iterdir():
        if item.is_dir() and item.name.lower() == lowered:
            return item
    raise FileNotFoundError(f"unknown DomSLEIGH processor family: {value}")


def list_processors() -> list[str]:
    root = bank_root()
    if not root.is_dir():
        return []
    return sorted(path.name for path in root.iterdir() if path.is_dir())


def load_processor(
    processor: Processors | str | Path,
    *,
    variant: str | None = None,
    rich: bool = True,
    strict: bool = False,
) -> ProcessorBundle:
    root = processor_path(processor)
    language_dir = root / "data" / "languages"
    if not language_dir.is_dir():
        language_dir = root

    slaspec_path = _choose(language_dir, ".slaspec", variant)
    pspec_path = _choose(language_dir, ".pspec", variant)
    cspec_path = _choose(language_dir, ".cspec", variant)

    family_name = root.name
    arch = Architecture(name=variant or (slaspec_path.stem if slaspec_path else family_name), root=str(root))
    errors: list[str] = []

    if pspec_path is not None:
        try:
            arch.pspec = parse_pspec(pspec_path)
            arch.sources.append(str(pspec_path))
        except Exception as exc:
            errors.append(f"pspec:{type(exc).__name__}:{exc}")
            if strict:
                raise
    if cspec_path is not None:
        try:
            arch.cspec = parse_cspec(cspec_path)
            arch.sources.append(str(cspec_path))
        except Exception as exc:
            errors.append(f"cspec:{type(exc).__name__}:{exc}")
            if strict:
                raise
    if slaspec_path is not None:
        try:
            arch.slaspec = parse_slaspec(slaspec_path, include_paths=[language_dir])
            arch.sources.append(str(slaspec_path))
        except Exception as exc:
            errors.append(f"slaspec:{type(exc).__name__}:{exc}")
            if strict:
                raise

    richspec = None
    if rich and slaspec_path is not None:
        try:
            richspec = load_richspec(slaspec_path, include_paths=[language_dir])
        except Exception as exc:
            errors.append(f"richspec:{type(exc).__name__}:{exc}")
            if strict:
                raise

    arch.metadata["family"] = family_name
    arch.metadata["variant"] = variant
    if errors:
        arch.metadata["load_errors"] = errors
    return ProcessorBundle(architecture=arch, root=root, language_dir=language_dir, richspec=richspec)


def load_pcps(processor: Processors | str | Path, **kwargs: Any) -> ProcessorControlPlaneSpec:
    return load_processor(processor, rich=False, **kwargs).control_plane()


def load_pdps(processor: Processors | str | Path, **kwargs: Any) -> ProcessorDataPlaneSpec:
    return load_processor(processor, rich=True, **kwargs).data_plane()


def _choose(language_dir: Path, suffix: str, variant: str | None) -> Path | None:
    files = sorted(language_dir.glob(f"*{suffix}"))
    if not files:
        return None
    if variant:
        needle = variant.lower()
        exact = [path for path in files if path.stem.lower() == needle]
        if exact:
            return exact[0]
        contains = [path for path in files if needle in path.stem.lower()]
        if contains:
            return contains[0]
    preferred = [path for path in files if path.stem.lower() == language_dir.parent.parent.name.lower()]
    if preferred:
        return preferred[0]
    non_be = [path for path in files if not path.stem.lower().endswith(("be", "_be"))]
    return non_be[0] if non_be else files[0]


__all__ = [
    "Processors", "Formats", "Items", "ProcessorBundle",
    "bank_root", "processor_family", "processor_path", "list_processors",
    "load_processor", "load_pcps", "load_pdps",
]
