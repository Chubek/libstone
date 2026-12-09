"""Parser and models for Ghidra SLEIGH ``.slaspec``/``.sinc`` files.

SLEIGH is intentionally permissive and has grown over many Ghidra releases.
This module captures the structural declarations used by tooling while
retaining source fragments for constructs that are not yet modelled.
"""
from __future__ import annotations

from pydantic import BaseModel, ConfigDict, Field
from pathlib import Path
import re
from typing import Any, Iterable

from .preprocessor import preprocess
from .slaspec_parser import SlaspecGroup, flatten, parse_units


class SleighSpace(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str
    space_type: str = "ram"
    size: int = 0
    default: bool = False
    wordsize: int = 1
    attributes: dict[str, Any] = Field(default_factory=dict)


class SleighToken(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str
    size: int
    fields: dict[str, tuple[int, int]] = Field(default_factory=dict)
    field_attributes: dict[str, list[str]] = Field(default_factory=dict)
    endian: str | None = None
    attributes: dict[str, Any] = Field(default_factory=dict)


class SleighVarnode(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str
    offset: int
    size: int
    space: str | None = None


class SleighContext(BaseModel):
    model_config = ConfigDict(extra="allow")
    name: str
    fields: dict[str, tuple[int, int]] = Field(default_factory=dict)
    field_attributes: dict[str, list[str]] = Field(default_factory=dict)
    attributes: dict[str, Any] = Field(default_factory=dict)


class PCodeOperation(BaseModel):
    model_config = ConfigDict(extra="allow")
    opcode: str
    inputs: list[str] = Field(default_factory=list)
    output: str | None = None
    text: str | None = None


class SleighConstructor(BaseModel):
    model_config = ConfigDict(extra="allow")
    table_name: str
    display_pattern: str = ""
    bit_pattern: list[str] = Field(default_factory=list)
    semantics: list[PCodeOperation] = Field(default_factory=list)
    source: str = ""
    exported: bool = False
    mnemonic: str | None = None
    operands: list[str] = Field(default_factory=list)


class SleighSpec(BaseModel):
    model_config = ConfigDict(extra="allow")
    endian: str | None = None
    alignment: int | None = None
    spaces: list[SleighSpace] = Field(default_factory=list)
    tokens: list[SleighToken] = Field(default_factory=list)
    varnodes: list[SleighVarnode] = Field(default_factory=list)
    contexts: list[SleighContext] = Field(default_factory=list)
    pcodeops: list[str] = Field(default_factory=list)
    constructors: list[SleighConstructor] = Field(default_factory=list)
    includes: list[str] = Field(default_factory=list)
    raw_definitions: list[str] = Field(default_factory=list)
    macros: list[dict[str, Any]] = Field(default_factory=list)
    attachments: list[dict[str, Any]] = Field(default_factory=list)
    with_blocks: list[dict[str, Any]] = Field(default_factory=list)
    defines: dict[str, str] = Field(default_factory=dict)
    datasets: dict[str, list[dict[str, Any]]] = Field(default_factory=dict)

    def to_dict(self) -> dict[str, Any]:
        return self.model_dump(mode="json")

    def model_dump_json(self, **kwargs: Any) -> str:
        return super().model_dump_json(**kwargs)


Spec = SleighSpec


def _number(s: str, default: int = 0) -> int:
    try:
        return int(str(s).strip().strip('"\''), 0)
    except (TypeError, ValueError):
        return default


def _input_text(source: str | bytes | Path) -> tuple[str, Path | None]:
    if isinstance(source, Path):
        return source.read_text(encoding="utf-8"), source
    if isinstance(source, bytes):
        return source.decode("utf-8"), None
    text = str(source)
    if "\n" in text:
        return text, None
    candidate = Path(text)
    if candidate.is_file():
        return candidate.read_text(encoding="utf-8"), candidate
    return text, None


def _normalize(items: Iterable[Any]) -> str:
    return " ".join(flatten(item) for item in items)


def _join(items: Iterable[Any], separator: str = " ") -> str:
    return separator.join(flatten(item) for item in items)


def _unit_source(unit: list[Any]) -> str:
    return _normalize(unit)


def _int(s: Any, default: int = 0) -> int:
    try:
        return int(str(s).strip().strip('"\''), 0)
    except (TypeError, ValueError):
        return default


def _value(s: Any) -> Any:
    text = str(s).strip().strip('"\'')
    if re.fullmatch(r"[+-]?0[xX][0-9a-fA-F]+|[+-]?0[bB][01]+|[+-]?0[oO][0-7]+|[+-]?\d+", text):
        try:
            return int(text, 0)
        except ValueError:
            return text
    return text


def _key_value_tail(unit: list[Any], start: int) -> tuple[dict[str, Any], set[str]]:
    """Extract ``key=value`` pairs and bare flags from a declaration tail."""
    attrs: dict[str, Any] = {}
    flags: set[str] = set()
    index = start
    while index < len(unit):
        item = unit[index]
        if isinstance(item, SlaspecGroup):
            index += 1
            continue
        if index + 2 < len(unit) and unit[index + 1] == "=" and not isinstance(unit[index + 2], SlaspecGroup):
            attrs[str(item).lower()] = _value(unit[index + 2])
            index += 3
            continue
        flags.add(str(item))
        index += 1
    return attrs, flags


def _bracket_words(unit: list[Any], index: int = 0) -> tuple[list[str], int]:
    """Return words from the first bracket group at or after *index*."""
    for pos in range(index, len(unit)):
        item = unit[pos]
        if isinstance(item, SlaspecGroup) and item.kind == "bracket":
            return [x for x in item.items if isinstance(x, str) and x != ","], pos + 1
    return [], len(unit)


def _parse_fields(unit: list[Any], start: int = 0) -> tuple[dict[str, tuple[int, int]], dict[str, list[str]]]:
    """Parse ``name = (lo, hi) [signed|hex|dec|noflow]*`` field definitions."""
    fields: dict[str, tuple[int, int]] = {}
    attributes: dict[str, list[str]] = {}
    modifiers = {"signed", "hex", "dec", "noflow"}
    index = start
    while index < len(unit):
        if index + 2 >= len(unit):
            break
        name, equals, definition = unit[index], unit[index + 1], unit[index + 2]
        if equals != "=" or not isinstance(definition, SlaspecGroup) or definition.kind != "paren":
            index += 1
            continue
        bits = [item for item in definition.items if item != ","]
        if len(bits) != 2:
            index += 1
            continue
        try:
            low = int(str(bits[0]).strip(), 0)
            high = int(str(bits[1]).strip(), 0)
        except (TypeError, ValueError):
            index += 1
            continue
        key = str(name)
        fields[key] = (low, high)
        index += 3
        mods: list[str] = []
        while index < len(unit) and isinstance(unit[index], str) and unit[index] in modifiers:
            mods.append(unit[index])
            index += 1
        attributes[key] = mods
    return fields, attributes


def _split_group_statements(group: SlaspecGroup) -> list[str]:
    statements: list[str] = []
    current: list[Any] = []
    for item in group.items:
        if item == ";":
            text = _normalize(current)
            if text:
                statements.append(text)
            current = []
        else:
            current.append(item)
    text = _normalize(current)
    if text:
        statements.append(text)
    return statements


def _split_args(text: str) -> list[str]:
    """Split comma-separated arguments while respecting nested brackets."""
    result, start, depth = [], 0, 0
    pairs = {"(": ")", "[": "]"}
    stack: list[str] = []
    for index, char in enumerate(text):
        if char in pairs:
            stack.append(pairs[char])
        elif stack and char == stack[-1]:
            stack.pop()
        elif char == "," and not stack:
            result.append(text[start:index].strip())
            start = index + 1
    result.append(text[start:].strip())
    return [part for part in result if part]


def _parse_semantics_statement(stmt: str) -> PCodeOperation:
    text = " ".join(stmt.split())
    output: str | None = None
    rest = text
    depth = 0
    pairs = {"(": ")", "[": "]"}
    stack: list[str] = []
    for index, char in enumerate(text):
        if char in pairs:
            stack.append(pairs[char])
        elif stack and char == stack[-1]:
            stack.pop()
        elif char == "=" and not stack:
            output = text[:index].strip()
            rest = text[index + 1:].strip()
            break

    opcode = ""
    inputs: list[str] = []
    if rest:
        match = re.match(r"([A-Za-z_][\w:]*)\s*(?:\((.*)\))?$", rest, re.S)
        if match:
            opcode = match.group(1)
            args = match.group(2)
            inputs = _split_args(args) if args else []
        else:
            pieces = rest.split()
            opcode = pieces[0] if pieces else ""
            inputs = pieces[1:]
    return PCodeOperation(opcode=opcode, inputs=inputs, output=output, text=text)


def _parse_semantics(group: SlaspecGroup) -> list[PCodeOperation]:
    return [_parse_semantics_statement(stmt) for stmt in _split_group_statements(group)]


def _parse_constructor(unit: list[Any]) -> SleighConstructor | None:
    try:
        is_index = next(i for i, item in enumerate(unit) if item == "is")
    except StopIteration:
        return None
    head = unit[:is_index]
    tail = unit[is_index + 1:]
    body_group = next((item for item in tail if isinstance(item, SlaspecGroup) and item.kind == "brace"), None)
    pattern = tail
    if body_group is not None:
        brace_index = next(i for i, item in enumerate(tail) if item is body_group)
        pattern = tail[:brace_index]

    exported = "export" in head
    clean_head = [item for item in head if item != "export"]
    table_name = "instruction"
    display_items: list[Any] = list(clean_head)
    if ":" in clean_head:
        colon = clean_head.index(":")
        if colon == 0:
            display_items = clean_head[1:]
        else:
            table_name = _normalize(clean_head[:colon])
            display_items = clean_head[colon + 1:]

    display = _normalize(display_items)
    mnemonic: str | None = None
    operands: list[str] = []
    if display:
        first = display_items[0]
        if isinstance(first, str):
            mnemonic = first
            operands = [_normalize([item]) for item in display_items[1:]]

    pattern_source = _normalize(pattern)
    bit_pattern = [part.strip() for part in re.split(r"\s*&\s*", pattern_source) if part.strip()]
    semantics = _parse_semantics(body_group) if body_group else []
    return SleighConstructor(
        table_name=table_name,
        display_pattern=display,
        bit_pattern=bit_pattern,
        semantics=semantics,
        source=_unit_source(unit),
        exported=exported,
        mnemonic=mnemonic,
        operands=operands,
    )


def _parse_space(unit: list[Any]) -> SleighSpace | None:
    if len(unit) < 3 or unit[:2] != ["define", "space"]:
        return None
    name = str(unit[2])
    attrs, flags = _key_value_tail(unit, 3)
    return SleighSpace(
        name=name,
        space_type=str(attrs.get("type", "ram")),
        size=_int(attrs.get("size", 0)),
        default="default" in flags,
        wordsize=_int(attrs.get("wordsize", 1)),
        attributes=attrs,
    )


def _parse_token(unit: list[Any]) -> SleighToken | None:
    if len(unit) < 5 or unit[:2] != ["define", "token"]:
        return None
    size_group = unit[3] if len(unit) > 3 else None
    if not isinstance(size_group, SlaspecGroup) or size_group.kind != "paren":
        return None
    size_items = [item for item in size_group.items if item != ","]
    size = _int(size_items[0]) if size_items else 0
    endian: str | None = None
    start = 4
    if start + 2 < len(unit) and unit[start] == "endian" and unit[start + 1] == "=":
        endian = str(unit[start + 2]).strip('"')
        start += 3
    fields, field_attributes = _parse_fields(unit, start)
    attrs, flags = _key_value_tail(unit, start)
    return SleighToken(
        name=str(unit[2]),
        size=size,
        fields=fields,
        field_attributes=field_attributes,
        endian=endian,
        attributes={**attrs, **({"default": True} if "default" in flags else {})},
    )


def _parse_context(unit: list[Any]) -> SleighContext | None:
    if len(unit) < 3 or unit[:2] != ["define", "context"]:
        return None
    fields, field_attributes = _parse_fields(unit, 3)
    return SleighContext(name=str(unit[2]), fields=fields, field_attributes=field_attributes)


def _parse_registers(unit: list[Any]) -> list[SleighVarnode]:
    if len(unit) < 6 or unit[:2] != ["define", "register"]:
        return []
    offset = size = 0
    for index, item in enumerate(unit):
        if item == "offset" and index + 2 < len(unit) and unit[index + 1] == "=":
            offset = _int(unit[index + 2])
        if item == "size" and index + 2 < len(unit) and unit[index + 1] == "=":
            size = _int(unit[index + 2])
    space_name = str(unit[2])
    names, _ = _bracket_words(unit, 3)
    if not names:
        names = [str(item) for item in unit[3:] if isinstance(item, str) and item not in {"offset", "size", "="}]
    if not names:
        names = [space_name]
    return [SleighVarnode(name=name, offset=offset, size=size, space=space_name) for name in names]


def _parse_pcodeops(unit: list[Any]) -> list[str]:
    if len(unit) < 3 or unit[:2] != ["define", "pcodeop"]:
        return []
    return [str(item) for item in unit[2:] if isinstance(item, str)]


def _parse_macro(unit: list[Any]) -> dict[str, Any] | None:
    if not unit or unit[0] != "macro":
        return None
    body = next((item for item in unit if isinstance(item, SlaspecGroup) and item.kind == "brace"), None)
    header_items = [item for item in unit if not (isinstance(item, SlaspecGroup) and item.kind == "brace")]
    name = str(unit[1]) if len(unit) > 1 and isinstance(unit[1], str) else ""
    arguments: list[str] = []
    for item in unit[2:]:
        if isinstance(item, SlaspecGroup) and item.kind == "paren":
            arguments = [str(x) for x in item.items if x != ","]
            break
    return {
        "name": name,
        "arguments": arguments,
        "header": _normalize(header_items),
        "body": flatten(body) if body else "",
        "statements": _split_group_statements(body) if body else [],
        "source": _unit_source(unit),
    }


def _parse_attachment(unit: list[Any]) -> dict[str, Any] | None:
    if len(unit) < 2 or unit[0] != "attach":
        return None
    kind = str(unit[1])
    tail = unit[2:]
    bracket_groups = [item for item in tail if isinstance(item, SlaspecGroup) and item.kind == "bracket"]
    first_group_index = next((i for i, item in enumerate(tail) if item is bracket_groups[0]), len(tail)) if bracket_groups else len(tail)
    prefix = [str(item) for item in tail[:first_group_index] if isinstance(item, str)]
    names: list[str] = []
    values: list[str] = []

    if kind == "values":
        if bracket_groups:
            values = [str(x) for x in bracket_groups[-1].items if x != ","]
            if len(bracket_groups) > 1:
                names = [str(x) for x in bracket_groups[0].items if x != ","]
            else:
                names = prefix
        else:
            names = prefix
    else:
        if bracket_groups:
            names = [str(x) for x in bracket_groups[0].items if x != ","]
            if len(bracket_groups) > 1:
                values = [str(x) for x in bracket_groups[1].items if x != ","]
        elif prefix:
            names = prefix
    return {
        "kind": kind,
        "names": names,
        "values": values,
        "source": _unit_source(unit),
    }


def _parse_defines(text: str) -> dict[str, str]:
    defines: dict[str, str] = {}
    for match in re.finditer(r"(?m)^\s*@define\s+([A-Za-z_]\w*)\s+(.+?)\s*(?:#.*)?$", text):
        value = match.group(2).strip()
        if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
            value = value[1:-1]
        defines[match.group(1)] = value
    return defines


def _strip_trailing_comments(text: str) -> str:
    """Remove BaseLexer ``LINECOMMENT`` text while preserving display ``#``."""
    def find_comment_start(line: str) -> int:
        escaped = False
        in_qstring = False
        for index, char in enumerate(line):
            if escaped:
                escaped = False
                continue
            if char == "\\" and in_qstring:
                escaped = True
                continue
            if char == '"':
                in_qstring = not in_qstring
                continue
            if char == "#" and not in_qstring:
                return index
        return -1

    cleaned: list[str] = []
    for line in text.splitlines(keepends=True):
        newline = ""
        body = line
        if body.endswith("\r\n"):
            body, newline = body[:-2], "\r\n"
        elif body.endswith(("\n", "\r")):
            body, newline = body[:-1], body[-1]

        hash_index = find_comment_start(body)
        if hash_index >= 0:
            prefix = body[:hash_index]
            display_before_is = re.match(r"^\s*:", body) and not re.search(r"\bis\b", prefix)
            if not display_before_is:
                body = prefix.rstrip()
        cleaned.append(body + newline)
    return "".join(cleaned)


def parse_slaspec(source: str | bytes | Path, *, include_paths: list[str | Path] | None = None,
                  strict_includes: bool = False) -> SleighSpec:
    """Parse preprocessed SLEIGH source with the SLY lexer/parser."""
    text, filename = _input_text(source)
    includes = re.findall(r"@include\s+[\"<]([^\">]+)[\">]", text)
    text = preprocess(text, filename=filename, include_paths=include_paths,
                       strict=strict_includes)
    text = _strip_trailing_comments(text)

    units = parse_units(text)
    spec = SleighSpec(includes=includes, defines=_parse_defines(text))
    datasets: dict[str, list[dict[str, Any]]] = {
        "declarations": [], "macros": [], "attachments": [], "constructors": [], "with_blocks": []
    }

    queue = list(units)
    while queue:
        unit = queue.pop(0)
        if not unit:
            continue
        head = str(unit[0])

        if head == "define":
            declaration = unit[1] if len(unit) > 1 else ""
            if declaration == "endian" and len(unit) >= 4 and unit[2] == "=":
                spec.endian = str(unit[3]).strip('"').lower()
                datasets["declarations"].append({"kind": "endian", "value": spec.endian})
                continue
            if declaration == "alignment" and len(unit) >= 4 and unit[2] == "=":
                spec.alignment = _int(unit[3])
                datasets["declarations"].append({"kind": "alignment", "value": spec.alignment})
                continue
            if declaration == "space":
                space = _parse_space(unit)
                if space:
                    spec.spaces.append(space)
                    datasets["declarations"].append({"kind": "space", **space.model_dump(mode="json")})
                    continue
            if declaration == "token":
                token = _parse_token(unit)
                if token:
                    spec.tokens.append(token)
                    datasets["declarations"].append({"kind": "token", **token.model_dump(mode="json")})
                    continue
            if declaration == "context":
                context = _parse_context(unit)
                if context:
                    spec.contexts.append(context)
                    datasets["declarations"].append({"kind": "context", **context.model_dump(mode="json")})
                    continue
            if declaration == "register":
                registers = _parse_registers(unit)
                if registers:
                    spec.varnodes.extend(registers)
                    datasets["declarations"].extend(
                        {"kind": "varnode", **register.model_dump(mode="json")} for register in registers
                    )
                    continue
            if declaration == "pcodeop":
                pcodeops = _parse_pcodeops(unit)
                if pcodeops:
                    spec.pcodeops.extend(pcodeops)
                    datasets["declarations"].append({"kind": "pcodeop", "names": pcodeops})
                    continue
            source = _unit_source(unit)
            spec.raw_definitions.append(source)
            datasets["declarations"].append({"kind": "raw", "source": source})
            continue

        if head == "macro":
            macro = _parse_macro(unit)
            if macro:
                spec.macros.append(macro)
                datasets["macros"].append(macro)
            continue

        if head == "attach":
            attachment = _parse_attachment(unit)
            if attachment:
                spec.attachments.append(attachment)
                datasets["attachments"].append(attachment)
            continue

        if head == "with":
            body = next((item for item in unit if isinstance(item, SlaspecGroup) and item.kind == "brace"), None)
            header = _normalize(item for item in unit if item is not body)
            with_block = {"header": header, "source": _unit_source(unit)}
            spec.with_blocks.append(with_block)
            datasets["with_blocks"].append(with_block)
            if body is not None:
                nested_source = _join(body.items)
                try:
                    queue[0:0] = parse_units(nested_source)
                except (SyntaxError, RecursionError):
                    spec.raw_definitions.append(_unit_source(unit))
                    datasets["declarations"].append({"kind": "raw", "source": _unit_source(unit)})
            continue

        if "is" in unit:
            constructor = _parse_constructor(unit)
            if constructor:
                spec.constructors.append(constructor)
                datasets["constructors"].append(constructor.model_dump(mode="json"))
            continue

        source = _unit_source(unit)
        spec.raw_definitions.append(source)
        datasets["declarations"].append({"kind": "raw", "source": source})

    spec.datasets = datasets
    return spec


def load_slaspec(source: str | bytes | Path, **kwargs: Any) -> SleighSpec:
    return parse_slaspec(source, **kwargs)


__all__ = [
    "SleighSpace", "SleighToken", "SleighVarnode", "SleighContext",
    "PCodeOperation", "SleighConstructor", "SleighSpec", "Spec",
    "parse_slaspec", "load_slaspec",
]
