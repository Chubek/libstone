"""Composable loading pipeline and in-memory architecture contracts."""
from __future__ import annotations
from pathlib import Path
from typing import Any, Callable, Iterable
from pydantic import BaseModel, ConfigDict, Field
from .pspec import Pspec, parse_pspec
from .slaspec import SleighSpec, parse_slaspec
from .cspec import Cspec, parse_cspec

class Architecture(BaseModel):
    model_config = ConfigDict(arbitrary_types_allowed=True, extra="allow")
    name: str
    root: str | None = None
    pspec: Pspec | None = None
    slaspec: SleighSpec | None = None
    cspec: Cspec | None = None
    sources: list[str] = Field(default_factory=list)
    metadata: dict[str, Any] = Field(default_factory=dict)

    @property
    def processor(self) -> str | None:
        return self.pspec.processor if self.pspec else self.name

    def to_dict(self) -> dict[str, Any]:
        return self.model_dump(mode="json")


class ArchitectureDescriptor(BaseModel):
    """Index entry for one architecture variant in a SLEIGH library."""
    model_config = ConfigDict(extra="allow")
    name: str
    family: str
    slaspec: list[str] = Field(default_factory=list)
    pspec: list[str] = Field(default_factory=list)
    cspec: list[str] = Field(default_factory=list)
    extensions: list[str] = Field(default_factory=list)


def discover_architectures(root: str | Path) -> list[ArchitectureDescriptor]:
    """Discover every SLEIGH architecture family and variant below *root*.

    Both layouts shipped by Ghidra are supported: ``root/FAMILY`` and
    ``root/slaspec/FAMILY``.  The result is deterministic and de-duplicated.
    """
    base = Path(root)
    if not base.is_dir():
        raise FileNotFoundError(base)
    files = sorted({*base.rglob("*.slaspec"), *base.rglob("*.sinc")})
    pspecs = sorted(base.rglob("*.pspec"))
    cspecs = sorted(base.rglob("*.cspec"))
    groups: dict[str, ArchitectureDescriptor] = {}
    for path in files:
        family = path.parent.name
        key = f"{family}:{path.stem}".lower()
        item = groups.setdefault(key, ArchitectureDescriptor(name=path.stem, family=family))
        item.slaspec.append(str(path))
        item.extensions = sorted(set(item.extensions) | {path.stem})
        sibling = path.with_suffix(".pspec")
        if sibling.is_file(): item.pspec.append(str(sibling))
        csibling = path.with_suffix(".cspec")
        if csibling.is_file(): item.cspec.append(str(csibling))
    for path in pspecs:
        key = f"{path.parent.name}:{path.stem}".lower()
        item = groups.setdefault(key, ArchitectureDescriptor(name=path.stem, family=path.parent.name))
        if str(path) not in item.pspec: item.pspec.append(str(path))
    for path in cspecs:
        key = f"{path.parent.name}:{path.stem}".lower()
        item = groups.setdefault(key, ArchitectureDescriptor(name=path.stem, family=path.parent.name))
        if str(path) not in item.cspec: item.cspec.append(str(path))
    return sorted(groups.values(), key=lambda item: (item.family.lower(), item.name.lower()))

class ParsePipeline:
    """Build an architecture by applying deterministic parser stages."""
    def __init__(self, *, include_paths: Iterable[str | Path] = (), defines: dict[str, Any] | None = None,
                 strict_includes: bool = False):
        self.include_paths = list(include_paths)
        self.defines = defines or {}
        self.strict_includes = strict_includes
        self._stages: list[Callable[[Architecture], Architecture]] = []

    def use(self, stage: Callable[[Architecture], Architecture]) -> "ParsePipeline":
        self._stages.append(stage); return self

    def parse(self, source: str | Path, *, name: str | None = None) -> Architecture:
        p = Path(source)
        if p.is_dir():
            ps = next(iter(sorted(p.glob("*.pspec"))), None)
            cs = next(iter(sorted(p.glob("*.cspec"))), None)
            ss = next(iter(sorted(p.glob("*.slaspec"))), None)
            if ss is None:
                ss = next(iter(sorted(p.glob("*.sinc"))), None)
            root = p
        else:
            root = p.parent
            ps = p if p.suffix.lower() == ".pspec" else next(iter(sorted(root.glob("*.pspec"))), None)
            cs = p if p.suffix.lower() == ".cspec" else next(iter(sorted(root.glob("*.cspec"))), None)
            ss = p if p.suffix.lower() in {".slaspec", ".sinc"} else next(iter(sorted(root.glob("*.slaspec"))), None)
        arch = Architecture(name=name or (root.name if root else p.stem), root=str(root))
        if ps and ps.is_file(): arch.pspec = parse_pspec(ps); arch.sources.append(str(ps))
        if cs and cs.is_file(): arch.cspec = parse_cspec(cs); arch.sources.append(str(cs))
        if ss and ss.is_file():
            arch.slaspec = parse_slaspec(ss, include_paths=self.include_paths + [root], strict_includes=self.strict_includes)
            arch.sources.append(str(ss))
        for stage in self._stages: arch = stage(arch)
        return arch

def load_architecture(source: str | Path, *, name: str | None = None, **kwargs: Any) -> Architecture:
    return ParsePipeline(**kwargs).parse(source, name=name)

__all__ = ["Architecture", "ArchitectureDescriptor", "discover_architectures", "ParsePipeline", "load_architecture"]
