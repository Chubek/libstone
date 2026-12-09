"""Processor Control-Plane Specs (``.pcps``) for DomSLEIGH.

The control plane is the architecture metadata a consumer needs before it
asks for instruction data: spaces, registers, context fields, pspec/cspec
properties, and declared p-code user operations.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from .serialize_json import dumps as json_dumps, to_data


@dataclass
class ProcessorControlPlaneSpec:
    name: str
    processor: str | None = None
    endian: str | None = None
    alignment: int | None = None
    spaces: list[dict[str, Any]] = field(default_factory=list)
    registers: list[dict[str, Any]] = field(default_factory=list)
    contexts: list[dict[str, Any]] = field(default_factory=list)
    memory_maps: list[dict[str, Any]] = field(default_factory=list)
    compiler: dict[str, Any] = field(default_factory=dict)
    properties: dict[str, Any] = field(default_factory=dict)
    pcodeops: list[str] = field(default_factory=list)
    sources: list[str] = field(default_factory=list)
    metadata: dict[str, Any] = field(default_factory=dict)

    @classmethod
    def from_architecture(cls, architecture: Any) -> "ProcessorControlPlaneSpec":
        slaspec = getattr(architecture, "slaspec", None)
        pspec = getattr(architecture, "pspec", None)
        cspec = getattr(architecture, "cspec", None)

        spaces = [_model_dict(item) for item in getattr(slaspec, "spaces", [])]
        registers = [_model_dict(item) for item in getattr(slaspec, "varnodes", [])]
        contexts = [_model_dict(item) for item in getattr(slaspec, "contexts", [])]
        memory_maps = [_model_dict(item) for item in getattr(pspec, "memory_maps", [])]

        properties: dict[str, Any] = {}
        for prop in getattr(pspec, "properties", []) or []:
            name = getattr(prop, "name", "")
            if name:
                properties[name] = getattr(prop, "value", None)

        compiler = _model_dict(cspec) if cspec is not None else {}
        return cls(
            name=getattr(architecture, "name", None) or getattr(pspec, "processor", None) or "unknown",
            processor=getattr(architecture, "processor", None),
            endian=getattr(slaspec, "endian", None),
            alignment=getattr(slaspec, "alignment", None),
            spaces=spaces,
            registers=registers,
            contexts=contexts,
            memory_maps=memory_maps,
            compiler=compiler,
            properties=properties,
            pcodeops=sorted(set(getattr(slaspec, "pcodeops", []) or [])),
            sources=list(getattr(architecture, "sources", []) or []),
            metadata=dict(getattr(architecture, "metadata", {}) or {}),
        )

    @classmethod
    def from_path(cls, source: str | Path, **kwargs: Any) -> "ProcessorControlPlaneSpec":
        from .sleigh import load_processor

        return load_processor(source, **kwargs).control_plane()

    def to_dict(self) -> dict[str, Any]:
        return to_data(self)

    def dumps(self, *, format: str = "json", **kwargs: Any) -> str:
        fmt = format.lower()
        if fmt in {"json", "pcps"}:
            return json_dumps(self, indent=kwargs.pop("indent", 2), **kwargs)
        if fmt in {"yaml", "yml"}:
            from .serialize_yaml import dumps

            return dumps(self, sort_keys=False, **kwargs)
        raise ValueError(f"unsupported PCPS format: {format}")

    def dump_to_file(self, path: str | Path, *, format: str | None = None, **kwargs: Any) -> Path:
        target = Path(path)
        fmt = format or target.suffix.lstrip(".") or "json"
        target.write_text(self.dumps(format=fmt, **kwargs), encoding="utf-8")
        return target


def _model_dict(value: Any) -> dict[str, Any]:
    if value is None:
        return {}
    if hasattr(value, "model_dump"):
        return value.model_dump(mode="json")
    if hasattr(value, "to_dict"):
        return value.to_dict()
    data = to_data(value)
    return data if isinstance(data, dict) else {"value": data}


MPUControlPlane = ProcessorControlPlaneSpec
PCPS = ProcessorControlPlaneSpec

__all__ = ["ProcessorControlPlaneSpec", "MPUControlPlane", "PCPS"]
