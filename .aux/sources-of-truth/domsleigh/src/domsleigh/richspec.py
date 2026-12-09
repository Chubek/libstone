"""A structurally-complete SLEIGH model: real bit-pattern constraints and
real p-code expression/statement trees, built on top of the existing
lossless :mod:`domsleigh.slaspec_parser` token-grouping pass.

This sits *underneath* :mod:`domsleigh.slaspec` (which remains the
pydantic-based, "extract what's easy" document model used for tooling that
just wants an index of an architecture's declarations). ``richspec`` is for
consumers -- like :mod:`domsleigh.decoder` -- that need to actually decode
bytes into semantics: it keeps the real constraint/expression trees that
:mod:`domsleigh.slaspec` currently flattens into best-effort strings.

Deliberately has no dependency on ``pydantic``.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from .pattern_ast import Pattern, parse_pattern
from .pcode_ast import Stmt, parse_statements
from .preprocessor import preprocess
from .slaspec import _strip_trailing_comments
from .slaspec_parser import SlaspecGroup, parse_units


# ---------------------------------------------------------------------------
# Declarations
# ---------------------------------------------------------------------------

@dataclass
class FieldDef:
    lo: int
    hi: int
    signed: bool = False
    hexdisplay: bool = True

    @property
    def nbits(self) -> int:
        return self.hi - self.lo + 1


@dataclass
class TokenDef:
    name: str
    size_bits: int
    big_endian: bool
    fields: dict[str, FieldDef] = field(default_factory=dict)


@dataclass
class Macro:
    name: str
    params: list[str]
    body: list[Stmt]


@dataclass
class Constructor:
    table_name: str
    mnemonic: str | None
    display_operands: list[str]
    pattern: Pattern
    disassembly_actions: list[Stmt]
    semantics: list[Stmt]
    source: str = ""
    is_root: bool = False


@dataclass
class RichSpec:
    endian: str = "little"
    alignment: int = 1
    tokens: dict[str, TokenDef] = field(default_factory=dict)
    field_owner: dict[str, str] = field(default_factory=dict)  # field name -> token name
    attachments: dict[str, list[str]] = field(default_factory=dict)  # field -> [regname,...]
    macros: dict[str, Macro] = field(default_factory=dict)
    pcodeops: set[str] = field(default_factory=set)
    constructors: list[Constructor] = field(default_factory=list)
    tables: dict[str, list[Constructor]] = field(default_factory=dict)

    def field_def(self, name: str) -> FieldDef | None:
        token_name = self.field_owner.get(name)
        if token_name is None:
            return None
        return self.tokens[token_name].fields.get(name)


# ---------------------------------------------------------------------------
# Unit-level helpers (structural, not string-based)
# ---------------------------------------------------------------------------

def _text(item: Any) -> str:
    return item if isinstance(item, str) else str(item)


def _bracket_group(unit: list[Any], start: int = 0) -> SlaspecGroup | None:
    for item in unit[start:]:
        if isinstance(item, SlaspecGroup) and item.kind == "bracket":
            return item
    return None


def _bracket_words(group: SlaspecGroup | None) -> list[str]:
    if group is None:
        return []
    return [x for x in group.items if isinstance(x, str) and x != ","]


def _parse_token_def(unit: list[Any], big_endian_default: bool) -> TokenDef | None:
    # unit: ['define', 'token', NAME, ParenGroup(size[, 'endian'? not std]), field=..., ...]
    if len(unit) < 4 or unit[1] != "token":
        return None
    name = _text(unit[2])
    size_group = unit[3] if isinstance(unit[3], SlaspecGroup) else None
    size_bits = 0
    if size_group is not None:
        nums = [x for x in size_group.items if isinstance(x, str) and x.strip(":").lstrip("-").isdigit()]
        if nums:
            size_bits = int(nums[-1], 0)
    tok = TokenDef(name=name, size_bits=size_bits, big_endian=big_endian_default)
    index = 4
    modifiers = {"signed", "hex", "dec", "noflow"}
    while index + 2 < len(unit):
        fname, eq, definition = unit[index], unit[index + 1], unit[index + 2]
        if eq != "=" or not isinstance(definition, SlaspecGroup) or definition.kind != "paren":
            index += 1
            continue
        bits = [x for x in definition.items if x != ","]
        if len(bits) != 2:
            index += 1
            continue
        try:
            lo, hi = int(str(bits[0]), 0), int(str(bits[1]), 0)
        except ValueError:
            index += 1
            continue
        index += 3
        signed = False
        while index < len(unit) and isinstance(unit[index], str) and unit[index] in modifiers:
            if unit[index] == "signed":
                signed = True
            index += 1
        tok.fields[_text(fname)] = FieldDef(lo=lo, hi=hi, signed=signed)
    return tok


def _parse_attach_variables(unit: list[Any]) -> tuple[list[str], list[str]] | None:
    # unit: ['attach', 'variables', BracketGroup(fieldnames), BracketGroup(regnames)]
    if len(unit) < 2 or unit[0] != "attach" or unit[1] != "variables":
        return None
    groups = [g for g in unit if isinstance(g, SlaspecGroup) and g.kind == "bracket"]
    if len(groups) < 2:
        return None
    fields = _bracket_words(groups[0])
    values = _bracket_words(groups[1])
    return fields, values


def _parse_macro_unit(unit: list[Any]) -> Macro | None:
    # unit: ['macro', name, ParenGroup(params), BraceGroup(body)]
    if not unit or unit[0] != "macro":
        return None
    name = _text(unit[1])
    params_group = unit[2] if len(unit) > 2 and isinstance(unit[2], SlaspecGroup) else None
    params = [x for x in (params_group.items if params_group else ()) if isinstance(x, str) and x != ","]
    body_group = unit[3] if len(unit) > 3 and isinstance(unit[3], SlaspecGroup) else None
    try:
        body = parse_statements(body_group)
    except Exception:
        body = []
    return Macro(name=name, params=list(params), body=body)


def _split_pattern_groups(tail: list[Any]) -> tuple[list[Any], SlaspecGroup | None, SlaspecGroup | None]:
    """Split constructor tail (after 'is') into (pattern_tokens, action_group, body_group)."""
    body_group = None
    action_group = None
    pattern_end = len(tail)
    for i, item in enumerate(tail):
        if isinstance(item, SlaspecGroup) and item.kind == "brace":
            body_group = item
            pattern_end = i
            break
    for i in range(pattern_end):
        item = tail[i]
        if isinstance(item, SlaspecGroup) and item.kind == "bracket":
            action_group = item
            pattern_end = i
            break
    return list(tail[:pattern_end]), action_group, body_group


def _parse_constructor_unit(unit: list[Any]) -> Constructor | None:
    try:
        is_index = next(i for i, item in enumerate(unit) if item == "is")
    except StopIteration:
        return None
    head = unit[:is_index]
    tail = unit[is_index + 1:]

    clean_head = [item for item in head if item != "export"]
    table_name = "instruction"
    is_root = True
    display_items: list[Any] = list(clean_head)
    if ":" in clean_head:
        colon = clean_head.index(":")
        if colon == 0:
            display_items = clean_head[1:]
        else:
            table_name = _text(clean_head[colon - 1]) if False else "".join(
                _text(x) for x in clean_head[:colon]
            ).strip()
            display_items = clean_head[colon + 1:]
            is_root = False
    else:
        return None  # malformed

    mnemonic = None
    operands: list[str] = []
    if display_items and isinstance(display_items[0], str):
        mnemonic = display_items[0]
        operands = [_text(x) for x in display_items[1:] if x != ","]

    pattern_tokens, action_group, body_group = _split_pattern_groups(tail)
    try:
        pattern = parse_pattern(pattern_tokens)
    except Exception:
        pattern = parse_pattern([])
    try:
        actions = parse_statements(action_group)
    except Exception:
        actions = []
    try:
        semantics = parse_statements(body_group)
    except Exception:
        semantics = []

    return Constructor(
        table_name=table_name,
        mnemonic=mnemonic,
        display_operands=operands,
        pattern=pattern,
        disassembly_actions=actions,
        semantics=semantics,
        source=" ".join(_text(x) for x in unit),
        is_root=is_root,
    )


# ---------------------------------------------------------------------------
# Top-level build
# ---------------------------------------------------------------------------

def build_richspec(units: list[list[Any]]) -> RichSpec:
    spec = RichSpec()
    queue = list(units)
    while queue:
        unit = queue.pop(0)
        if not unit:
            continue
        head = unit[0]
        if head == "with":
            body = unit[2] if len(unit) > 2 and isinstance(unit[2], str) else ""
            if body:
                try:
                    queue[0:0] = parse_units(body)
                except Exception:
                    pass
            continue
        if head == "define":
            if len(unit) > 1 and unit[1] == "endian" and unit[2] == "=":
                spec.endian = _text(unit[3])
            elif len(unit) > 1 and unit[1] == "alignment" and unit[2] == "=":
                try:
                    spec.alignment = int(str(unit[3]), 0)
                except ValueError:
                    pass
            elif len(unit) > 1 and unit[1] == "token":
                tok = _parse_token_def(unit, big_endian_default=(spec.endian == "big"))
                if tok is not None:
                    spec.tokens[tok.name] = tok
                    for fname in tok.fields:
                        spec.field_owner[fname] = tok.name
            elif len(unit) > 1 and unit[1] == "pcodeop":
                spec.pcodeops.add(_text(unit[2]))
            continue
        if head == "attach":
            parsed = _parse_attach_variables(unit)
            if parsed is not None:
                fields, values = parsed
                for fname in fields:
                    spec.attachments[fname] = values
            continue
        if head == "macro":
            m = _parse_macro_unit(unit)
            if m is not None:
                spec.macros[m.name] = m
            continue
        ctor = _parse_constructor_unit(unit)
        if ctor is not None:
            spec.constructors.append(ctor)
            spec.tables.setdefault(ctor.table_name, []).append(ctor)
    return spec


def load_richspec(path: str | Path, *, include_paths: list[str | Path] | None = None,
                   defines: dict[str, str] | None = None) -> RichSpec:
    p = Path(path)
    src = preprocess(p.read_text(encoding="utf-8"), filename=p,
                      include_paths=include_paths or [p.parent], defines=defines)
    src = _strip_trailing_comments(src)
    return build_richspec(parse_units(src))


__all__ = [
    "FieldDef", "TokenDef", "Macro", "Constructor", "RichSpec",
    "build_richspec", "load_richspec",
]
