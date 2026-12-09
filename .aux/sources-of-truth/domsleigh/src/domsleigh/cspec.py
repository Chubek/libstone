"""Parser and AST for Ghidra SLEIGH compiler specifications (``.cspec``)."""
from __future__ import annotations

from pathlib import Path
from typing import Any
import xml.etree.ElementTree as ET

from pydantic import BaseModel, ConfigDict, Field


class CspecRange(BaseModel):
    model_config = ConfigDict(extra="allow")
    space: str | None = None
    first: int | None = None
    last: int | None = None
    attributes: dict[str, str] = Field(default_factory=dict)


class CspecVarnode(BaseModel):
    model_config = ConfigDict(extra="allow")
    kind: str
    name: str | None = None
    space: str | None = None
    offset: int | None = None
    size: int | None = None
    attributes: dict[str, str] = Field(default_factory=dict)


class StackPointer(BaseModel):
    model_config = ConfigDict(extra="allow")
    register_name: str | None = None
    space: str | None = None
    growth: str | None = None
    attributes: dict[str, str] = Field(default_factory=dict)

    @property
    def register(self) -> str | None:
        return self.register_name


class ParameterEntry(BaseModel):
    model_config = ConfigDict(extra="allow")
    minsize: int | None = None
    maxsize: int | None = None
    align: int | None = None
    metatype: str | None = None
    extension: str | None = None
    storage: list[CspecVarnode] = Field(default_factory=list)
    rules: list[dict[str, Any]] = Field(default_factory=list)
    attributes: dict[str, str] = Field(default_factory=dict)


class Prototype(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str
    extrapop: int | None = None
    stackshift: int | None = None
    strategy: str | None = None
    inputs: list[ParameterEntry] = Field(default_factory=list)
    outputs: list[ParameterEntry] = Field(default_factory=list)
    unaffected: list[CspecVarnode] = Field(default_factory=list)
    killedbycall: list[CspecVarnode] = Field(default_factory=list)
    input_rules: list[dict[str, Any]] = Field(default_factory=list)
    output_rules: list[dict[str, Any]] = Field(default_factory=list)
    attributes: dict[str, str] = Field(default_factory=dict)
    extras: list[dict[str, Any]] = Field(default_factory=list)


class DataOrganization(BaseModel):
    model_config = ConfigDict(extra="allow")
    values: dict[str, Any] = Field(default_factory=dict)
    size_alignment_map: list[dict[str, Any]] = Field(default_factory=list)
    attributes: dict[str, str] = Field(default_factory=dict)
    extras: list[dict[str, Any]] = Field(default_factory=list)


class Cspec(BaseModel):
    model_config = ConfigDict(extra="allow")
    attributes: dict[str, str] = Field(default_factory=dict)
    data_organization: DataOrganization | None = None
    globals: list[CspecRange] = Field(default_factory=list)
    stackpointer: StackPointer | None = None
    returnaddress: list[CspecVarnode] = Field(default_factory=list)
    default_proto: Prototype | None = None
    prototypes: list[Prototype] = Field(default_factory=list)
    properties: dict[str, Any] = Field(default_factory=dict)
    callfixups: list[dict[str, Any]] = Field(default_factory=list)
    callotherfixups: list[dict[str, Any]] = Field(default_factory=list)
    context_data: list[dict[str, Any]] = Field(default_factory=list)
    extras: list[dict[str, Any]] = Field(default_factory=list)

    def to_dict(self) -> dict[str, Any]:
        return self.model_dump(mode="json")


CompilerSpec = Cspec


def _input_text(source: str | bytes | Path) -> tuple[str, str | None]:
    if isinstance(source, Path):
        return source.read_text(encoding="utf-8"), str(source)
    if isinstance(source, bytes):
        return source.decode("utf-8"), None
    text = str(source)
    if text.lstrip().startswith("<") or "\n" in text:
        return text, None
    try:
        path = Path(text)
        if path.exists():
            return path.read_text(encoding="utf-8"), str(path)
    except (OSError, ValueError):
        pass
    return text, None


def _tag(elem: ET.Element) -> str:
    return elem.tag.rsplit("}", 1)[-1].lower()


def _int(value: Any) -> int | None:
    if value is None:
        return None
    try:
        return int(str(value), 0)
    except (TypeError, ValueError):
        return None


def _value(text: str | None) -> Any:
    if text is None:
        return None
    stripped = text.strip()
    if not stripped:
        return ""
    number = _int(stripped)
    return number if number is not None else stripped


def _element_dict(elem: ET.Element) -> dict[str, Any]:
    return {
        "tag": _tag(elem),
        "attributes": dict(elem.attrib),
        "text": (elem.text or "").strip() or None,
        "children": [_element_dict(child) for child in elem],
    }


def _storage(elem: ET.Element) -> CspecVarnode | None:
    tag = _tag(elem)
    if tag not in {"register", "varnode", "addr", "space"}:
        return None
    attrs = dict(elem.attrib)
    return CspecVarnode(
        kind=tag,
        name=attrs.get("name"),
        space=attrs.get("space"),
        offset=_int(attrs.get("offset")),
        size=_int(attrs.get("size")),
        attributes=attrs,
    )


def _range(elem: ET.Element) -> CspecRange:
    attrs = dict(elem.attrib)
    return CspecRange(
        space=attrs.get("space"),
        first=_int(attrs.get("first") or attrs.get("start") or attrs.get("min")),
        last=_int(attrs.get("last") or attrs.get("end") or attrs.get("max")),
        attributes=attrs,
    )


def _parameter_entry(elem: ET.Element) -> ParameterEntry:
    attrs = dict(elem.attrib)
    entry = ParameterEntry(
        minsize=_int(attrs.get("minsize")),
        maxsize=_int(attrs.get("maxsize")),
        align=_int(attrs.get("align")),
        metatype=attrs.get("metatype"),
        extension=attrs.get("extension"),
        attributes=attrs,
    )
    for child in elem:
        storage = _storage(child)
        if storage is not None:
            entry.storage.append(storage)
        elif _tag(child) == "rule":
            entry.rules.append(_element_dict(child))
        else:
            entry.rules.append(_element_dict(child))
    return entry


def _section_storage(elem: ET.Element) -> list[CspecVarnode]:
    result: list[CspecVarnode] = []
    for child in elem:
        storage = _storage(child)
        if storage is not None:
            result.append(storage)
    return result


def _prototype(elem: ET.Element) -> Prototype:
    attrs = dict(elem.attrib)
    proto = Prototype(
        name=attrs.get("name", ""),
        extrapop=_int(attrs.get("extrapop")),
        stackshift=_int(attrs.get("stackshift")),
        strategy=attrs.get("strategy"),
        attributes=attrs,
    )
    for child in elem:
        tag = _tag(child)
        if tag == "input":
            for item in child:
                if _tag(item) == "pentry":
                    proto.inputs.append(_parameter_entry(item))
                elif _tag(item) == "rule":
                    proto.input_rules.append(_element_dict(item))
                else:
                    proto.extras.append(_element_dict(item))
        elif tag == "output":
            for item in child:
                if _tag(item) == "pentry":
                    proto.outputs.append(_parameter_entry(item))
                elif _tag(item) == "rule":
                    proto.output_rules.append(_element_dict(item))
                else:
                    proto.extras.append(_element_dict(item))
        elif tag == "unaffected":
            proto.unaffected.extend(_section_storage(child))
        elif tag == "killedbycall":
            proto.killedbycall.extend(_section_storage(child))
        else:
            proto.extras.append(_element_dict(child))
    return proto


def _data_organization(elem: ET.Element) -> DataOrganization:
    data = DataOrganization(attributes=dict(elem.attrib))
    for child in elem:
        tag = _tag(child)
        if tag == "size_alignment_map":
            for entry in child:
                data.size_alignment_map.append({
                    key: (_int(value) if _int(value) is not None else value)
                    for key, value in entry.attrib.items()
                })
        elif "value" in child.attrib and not list(child):
            data.values[tag] = _value(child.attrib.get("value"))
        else:
            data.extras.append(_element_dict(child))
    return data


def parse_cspec(source: str | bytes | Path) -> Cspec:
    """Parse compiler-spec XML from a path, XML string, or UTF-8 bytes."""
    text, _ = _input_text(source)
    try:
        root = ET.fromstring(text)
    except ET.ParseError as exc:
        raise ValueError(f"invalid cspec XML: {exc}") from exc

    spec = Cspec(attributes=dict(root.attrib))
    for child in root:
        tag = _tag(child)
        attrs = dict(child.attrib)
        if tag == "data_organization":
            spec.data_organization = _data_organization(child)
        elif tag == "global":
            for item in child:
                if _tag(item) == "range":
                    spec.globals.append(_range(item))
                else:
                    spec.extras.append(_element_dict(item))
        elif tag == "stackpointer":
            spec.stackpointer = StackPointer(
                register_name=attrs.get("register"),
                space=attrs.get("space"),
                growth=attrs.get("growth"),
                attributes=attrs,
            )
        elif tag == "returnaddress":
            spec.returnaddress.extend(_section_storage(child))
        elif tag == "default_proto":
            proto_elem = next((item for item in child if _tag(item) == "prototype"), None)
            if proto_elem is not None:
                spec.default_proto = _prototype(proto_elem)
        elif tag == "prototype":
            spec.prototypes.append(_prototype(child))
        elif tag in {"property", "compiler_property"}:
            key = attrs.get("name") or attrs.get("key") or tag
            spec.properties[key] = attrs.get("value", _value(child.text))
        elif tag == "callfixup":
            spec.callfixups.append(_element_dict(child))
        elif tag == "callotherfixup":
            spec.callotherfixups.append(_element_dict(child))
        elif tag in {"context_data", "contextdata", "context_set"}:
            spec.context_data.append(_element_dict(child))
        else:
            spec.extras.append(_element_dict(child))
    return spec


def load_cspec(source: str | bytes | Path) -> Cspec:
    return parse_cspec(source)


__all__ = [
    "CspecRange", "CspecVarnode", "StackPointer", "ParameterEntry",
    "Prototype", "DataOrganization", "Cspec", "CompilerSpec",
    "parse_cspec", "load_cspec",
]
