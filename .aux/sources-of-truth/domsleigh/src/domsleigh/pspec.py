"""Parser and AST for Ghidra SLEIGH processor specifications (``.pspec``).

The pspec format is XML, but its schema varies slightly between Ghidra
versions.  The parser therefore keeps unknown attributes/elements instead of
discarding them and exposes a small, convenient typed core.
"""
from __future__ import annotations

from pydantic import BaseModel, ConfigDict, Field
from pathlib import Path
from typing import Any, Iterable
import xml.etree.ElementTree as ET


class ProcessorProperty(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str
    value: Any = None
    attributes: dict[str, str] = Field(default_factory=dict)


class RegisterProperties(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str
    attributes: dict[str, str] = Field(default_factory=dict)
    properties: dict[str, Any] = Field(default_factory=dict)


class MemoryMap(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str | None = None
    space: str | None = None
    start: int | None = None
    end: int | None = None
    attributes: dict[str, str] = Field(default_factory=dict)


class ContextData(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str | None = None
    fields: dict[str, tuple[int, int]] = Field(default_factory=dict)
    attributes: dict[str, str] = Field(default_factory=dict)


class Pspec(BaseModel):
    model_config = ConfigDict(extra="allow")
    """Root AST node.

    ``processor`` and ``properties`` contain the commonly used processor
    metadata; ``registers``, ``memory_maps`` and ``contexts`` expose the
    corresponding pspec sections.  Unrecognised XML is retained in
    ``extras`` as plain dictionaries.
    """

    processor: str | None = None
    properties: list[ProcessorProperty] = Field(default_factory=list)
    registers: list[RegisterProperties] = Field(default_factory=list)
    memory_maps: list[MemoryMap] = Field(default_factory=list)
    contexts: list[ContextData] = Field(default_factory=list)
    attributes: dict[str, str] = Field(default_factory=dict)
    extras: list[dict[str, Any]] = Field(default_factory=list)

    # Compatibility aliases used by clients that spell the format as Spec.
    @property
    def processor_properties(self) -> list[ProcessorProperty]:
        return self.properties

    def to_dict(self) -> dict[str, Any]:
        return self.model_dump(mode="json")

    def to_xml(self, *, encoding: str = "unicode") -> str | bytes:
        root = ET.Element("processor_spec", self.attributes or {})
        if self.processor and "name" not in root.attrib:
            root.set("name", self.processor)
        props = ET.SubElement(root, "properties")
        for prop in self.properties:
            attrs = dict(prop.attributes); attrs.setdefault("key", prop.name)
            if prop.value is not None: attrs.setdefault("value", str(prop.value))
            ET.SubElement(props, "property", attrs)
        for reg in self.registers:
            node = ET.SubElement(root, "register", dict(reg.attributes, name=reg.name))
            for key, value in reg.properties.items():
                ET.SubElement(node, "property", {"name": key, "value": str(value)})
        for mm in self.memory_maps:
            attrs = dict(mm.attributes)
            if mm.name is not None: attrs.setdefault("name", mm.name)
            if mm.space is not None: attrs.setdefault("space", mm.space)
            if mm.start is not None: attrs.setdefault("start", hex(mm.start))
            if mm.end is not None: attrs.setdefault("end", hex(mm.end))
            ET.SubElement(root, "memory", attrs)
        return ET.tostring(root, encoding=encoding)


ProcessorSpec = Pspec


def _input_text(source: str | bytes | Path) -> tuple[str, str | None]:
    if isinstance(source, Path):
        return source.read_text(encoding="utf-8"), str(source)
    if isinstance(source, bytes):
        return source.decode("utf-8"), None
    text = str(source)
    if text.lstrip().startswith("<") or "\n" in text:
        return text, None
    try:
        p = Path(text)
        if p.exists():
            return p.read_text(encoding="utf-8"), str(p)
    except (OSError, ValueError):
        pass
    return text, None


def _tag(elem: ET.Element) -> str:
    return elem.tag.rsplit("}", 1)[-1].lower()


def _value(text: str | None) -> Any:
    if text is None:
        return None
    s = text.strip()
    if not s:
        return ""
    try:
        return int(s, 0)
    except ValueError:
        return s


def _element_dict(elem: ET.Element) -> dict[str, Any]:
    return {
        "tag": _tag(elem),
        "attributes": dict(elem.attrib),
        "text": (elem.text or "").strip() or None,
        "children": [_element_dict(c) for c in elem],
    }


def parse_pspec(source: str | bytes | Path) -> Pspec:
    """Parse pspec XML from a path, XML string, or UTF-8 bytes."""
    text, _ = _input_text(source)
    try:
        root = ET.fromstring(text)
    except ET.ParseError as exc:
        raise ValueError(f"invalid pspec XML: {exc}") from exc

    spec = Pspec(processor=root.attrib.get("name"), attributes=dict(root.attrib))
    for elem in root.iter():
        if elem is root:
            continue
        tag = _tag(elem)
        attrs = dict(elem.attrib)
        if tag in {"processor", "language", "architecture"}:
            spec.processor = attrs.get("name") or (elem.text or "").strip() or spec.processor
        elif tag in {"property", "processorproperty"}:
            name = attrs.get("name") or attrs.get("key") or ""
            value = attrs.get("value", _value(elem.text))
            spec.properties.append(ProcessorProperty(name=name, value=value, attributes=attrs))
        elif tag in {"register", "registers", "register_properties", "registerproperties"}:
            name = attrs.get("name") or attrs.get("id") or ""
            props: dict[str, Any] = {}
            for k, v in attrs.items():
                if k not in {"name", "id"}:
                    props[k] = _value(v)
            for child in elem:
                cname = _tag(child)
                cvalue = child.attrib.get("value", _value(child.text))
                if cname in {"property", "field"}:
                    props[child.attrib.get("name", cname)] = cvalue
            spec.registers.append(RegisterProperties(name=name, attributes=attrs, properties=props))
        elif tag in {"memory", "memorymap", "range", "memory_map"}:
            def num(*keys: str) -> int | None:
                for key in keys:
                    if key in attrs:
                        try:
                            return int(attrs[key], 0)
                        except ValueError:
                            return None
                return None
            spec.memory_maps.append(MemoryMap(
                name=attrs.get("name"), space=attrs.get("space") or attrs.get("spaceid"),
                start=num("start", "min"), end=num("end", "max"), attributes=attrs))
        elif tag in {"context", "contextdata", "context_data"}:
            fields: dict[str, tuple[int, int]] = {}
            for child in elem:
                ca = child.attrib
                n = ca.get("name")
                if n is None:
                    continue
                try:
                    lo = int(ca.get("start", ca.get("low", "0")), 0)
                    hi = int(ca.get("end", ca.get("high", str(lo))), 0)
                    fields[n] = (lo, hi)
                except ValueError:
                    continue
            spec.contexts.append(ContextData(name=attrs.get("name"), fields=fields, attributes=attrs))
        elif elem is not root and tag not in {"registers"}:
            # Keep only top-level/section-like unknown nodes to avoid duplicate
            # entries for every nested implementation detail.
            if elem in list(root):
                spec.extras.append(_element_dict(elem))
    return spec


def load_pspec(source: str | bytes | Path) -> Pspec:
    return parse_pspec(source)


__all__ = [
    "ProcessorProperty", "RegisterProperties", "MemoryMap", "ContextData",
    "Pspec", "ProcessorSpec", "parse_pspec", "load_pspec",
]
