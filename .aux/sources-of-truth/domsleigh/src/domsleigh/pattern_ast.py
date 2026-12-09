"""Bit-pattern constraint AST and parser for SLEIGH constructor patterns.

A constructor header's pattern, e.g.::

    op1215=0xc & op0811=0x0 & rs & rt

is SLEIGH's *pequation*: an expression built from ``&`` (AND), ``|`` (OR),
parenthesised groups, and atoms that either constrain a field/context bit
range to a value (``field=value``, ``field!=value``, ``field<value``, ...)
or simply reference an operand (a bare field name or a subtable name) with
no constraint, binding it for use in the semantic section.

``&`` binds tighter than ``|`` (matching SLEIGH's grammar), and constructor
tails from :mod:`domsleigh.slaspec_parser` already group parenthesised
sub-patterns structurally, so -- as with :mod:`domsleigh.pcode_ast` -- this
is a small precedence-climbing parser over an already-lossless token list.
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Union

from .slaspec_parser import SlaspecGroup

_COMPARE_OPS = {"=", "!=", "<", "<=", ">", ">="}


@dataclass(frozen=True)
class FieldConstraint:
    field: str
    op: str
    value: int


@dataclass(frozen=True)
class OperandRef:
    """A bare field/context/subtable name with no explicit constraint."""
    name: str


@dataclass(frozen=True)
class PatAnd:
    parts: tuple["Pattern", ...]


@dataclass(frozen=True)
class PatOr:
    parts: tuple["Pattern", ...]


Pattern = Union[FieldConstraint, OperandRef, PatAnd, PatOr]


class PatternSyntaxError(SyntaxError):
    pass


def _parse_int(tok: str) -> int:
    return int(tok, 0)


class _Cursor:
    __slots__ = ("items", "pos")

    def __init__(self, items: list[Any]):
        self.items = items
        self.pos = 0

    def peek(self, ahead: int = 0) -> Any:
        i = self.pos + ahead
        return self.items[i] if i < len(self.items) else None

    def next(self) -> Any:
        tok = self.peek()
        self.pos += 1
        return tok

    def at_end(self) -> bool:
        return self.pos >= len(self.items)


def parse_pattern(items: list[Any]) -> Pattern:
    items = [item for item in items if item != "..."]  # ellipsis: "don't care about remaining bytes"
    if not items:
        return PatAnd(())
    cur = _Cursor(items)
    pat = _parse_or(cur)
    if not cur.at_end():
        raise PatternSyntaxError(f"trailing tokens in pattern: {cur.items[cur.pos:]!r}")
    return pat


def _parse_or(cur: _Cursor) -> Pattern:
    parts = [_parse_and(cur)]
    while cur.peek() == "|":
        cur.next()
        parts.append(_parse_and(cur))
    return parts[0] if len(parts) == 1 else PatOr(tuple(parts))


def _parse_and(cur: _Cursor) -> Pattern:
    parts = [_parse_atom(cur)]
    while cur.peek() == "&":
        cur.next()
        parts.append(_parse_atom(cur))
    return parts[0] if len(parts) == 1 else PatAnd(tuple(parts))


def _parse_atom(cur: _Cursor) -> Pattern:
    tok = cur.next()
    if isinstance(tok, SlaspecGroup) and tok.kind == "paren":
        return parse_pattern(list(tok.items))
    if not isinstance(tok, str):
        raise PatternSyntaxError(f"unexpected token in pattern: {tok!r}")
    nxt = cur.peek()
    if isinstance(nxt, str) and nxt in _COMPARE_OPS:
        cur.next()
        value_tok = cur.next()
        sign = 1
        if value_tok == "-":
            sign = -1
            value_tok = cur.next()
        return FieldConstraint(tok, nxt, sign * _parse_int(value_tok))
    return OperandRef(tok)


def constraint_fields(pattern: Pattern) -> set[str]:
    """All field/operand names referenced anywhere in *pattern*."""
    if isinstance(pattern, FieldConstraint):
        return {pattern.field}
    if isinstance(pattern, OperandRef):
        return {pattern.name}
    if isinstance(pattern, (PatAnd, PatOr)):
        out: set[str] = set()
        for part in pattern.parts:
            out |= constraint_fields(part)
        return out
    return set()


__all__ = [
    "FieldConstraint", "OperandRef", "PatAnd", "PatOr", "Pattern",
    "PatternSyntaxError", "parse_pattern", "constraint_fields",
]