"""Expression/statement AST and parser for SLEIGH's p-code semantic language.

This grammar is shared, byte-for-byte, between two places in a ``.slaspec``
file:

* a constructor's disassembly-action block: ``[ ... ]``
* a constructor's (or macro's) semantic body: ``{ ... }``

Both arrive here as a :class:`~domsleigh.slaspec_parser.SlaspecGroup` whose
``.items`` is a *lossless* list of string tokens interleaved with already
brace/paren/bracket-grouped sub-``SlaspecGroup`` nodes (see
``slaspec_parser._parse_group``). That means operator precedence is the only
thing left to resolve here -- parenthesisation is already structural, not
textual -- which keeps this parser a fairly small precedence-climbing parser
plus a flat statement splitter.

This module intentionally has zero dependency on ``sly``/``pydantic`` so it
can be unit tested or reused on its own.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any, Union

from .slaspec_parser import SlaspecGroup

# ---------------------------------------------------------------------------
# Expression AST
# ---------------------------------------------------------------------------


@dataclass(frozen=True)
class IntLit:
    value: int


@dataclass(frozen=True)
class Ident:
    name: str


@dataclass(frozen=True)
class Sized:
    """``expr:size`` -- an explicit byte-width annotation."""
    expr: "Expr"
    size: int


@dataclass(frozen=True)
class BitRange:
    """``expr[lsb,nbits]`` -- a sub-range of bits of a varnode."""
    expr: "Expr"
    lsb: int
    nbits: int


@dataclass(frozen=True)
class UnOp:
    op: str  # '-', '~', '!', 'f-'
    expr: "Expr"


@dataclass(frozen=True)
class BinOp:
    op: str
    lhs: "Expr"
    rhs: "Expr"


@dataclass(frozen=True)
class Call:
    name: str
    args: tuple["Expr", ...]


@dataclass(frozen=True)
class Deref:
    """``*[space]:size addr`` -- a memory/space load, used as an rvalue.

    ``space`` is ``None`` when unspecified (defaults to the architecture's
    default space at lowering time); ``size`` is ``None`` when the p-code op
    output size implicitly determines it (e.g. the LHS of an assignment).
    """
    space: str | None
    size: int | None
    addr: "Expr"


@dataclass(frozen=True)
class LabelRef:
    name: str


@dataclass(frozen=True)
class Indirect:
    """``[expr]`` used as a goto/call/return target -- jump to a computed
    address rather than a named symbol."""
    expr: "Expr"


Expr = Union[IntLit, Ident, Sized, BitRange, UnOp, BinOp, Call, Deref, LabelRef, Indirect]

# ---------------------------------------------------------------------------
# Statement AST
# ---------------------------------------------------------------------------


@dataclass(frozen=True)
class LocalDecl:
    name: str
    size: int | None


@dataclass(frozen=True)
class Label:
    name: str


@dataclass(frozen=True)
class Assign:
    target: Expr  # Ident | Sized(Ident) | BitRange(Ident)
    value: Expr


@dataclass(frozen=True)
class StoreAssign:
    deref: Deref
    value: Expr


@dataclass(frozen=True)
class ExprStmt:
    expr: Expr


@dataclass(frozen=True)
class If:
    cond: Expr
    target: Expr  # Ident | LabelRef | Indirect


@dataclass(frozen=True)
class Goto:
    target: Expr


@dataclass(frozen=True)
class CallStmt:
    target: Expr


@dataclass(frozen=True)
class Return:
    value: Expr | None


@dataclass(frozen=True)
class Build:
    table: str


@dataclass(frozen=True)
class CrossBuild:
    varnode: Expr
    table: str


@dataclass(frozen=True)
class Export:
    value: Expr


Stmt = Union[LocalDecl, Label, Assign, StoreAssign, ExprStmt, If, Goto,
             CallStmt, Return, Build, CrossBuild, Export]


class PcodeSyntaxError(SyntaxError):
    pass


# ---------------------------------------------------------------------------
# Parser
# ---------------------------------------------------------------------------

_ASSIGN_OPS = {"="}

# Precedence table, lowest to highest -- mirrors SLEIGH's SemanticParser.g /
# ordinary C precedence, extended with SLEIGH's signed/float op spellings.
_PRECEDENCE: list[set[str]] = [
    {"||", "^^"},
    {"&&"},
    {"|"},
    {"^"},
    {"&"},
    {"==", "!=", "f==", "f!="},
    {"<", ">", "<=", ">=", "s<", "s>", "s<=", "s>=", "f<", "f>", "f<=", "f>="},
    {"<<", ">>", "s>>"},
    {"+", "-", "f+", "f-"},
    {"*", "/", "%", "s/", "s%", "f*", "f/"},
]
_UNARY_OPS = {"-", "~", "!", "f-"}


def _is_int_literal(tok: Any) -> bool:
    if not isinstance(tok, str) or not tok:
        return False
    return tok[0].isdigit()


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

    def expect(self, text: str) -> Any:
        tok = self.next()
        if tok != text:
            raise PcodeSyntaxError(f"expected {text!r}, got {tok!r}")
        return tok


def _split_args(group_items: list[Any]) -> list[list[Any]]:
    """Split a paren-group's items on top-level commas."""
    args: list[list[Any]] = []
    current: list[Any] = []
    for item in group_items:
        if item == ",":
            args.append(current)
            current = []
        else:
            current.append(item)
    if current or args:
        args.append(current)
    return [a for a in args if a]


def parse_expr(items: list[Any]) -> Expr:
    cur = _Cursor(items)
    expr = _parse_binary(cur, 0)
    if not cur.at_end():
        raise PcodeSyntaxError(f"trailing tokens in expression: {cur.items[cur.pos:]!r}")
    return expr


def _parse_binary(cur: _Cursor, level: int) -> Expr:
    if level >= len(_PRECEDENCE):
        return _parse_unary(cur)
    lhs = _parse_binary(cur, level + 1)
    while True:
        tok = cur.peek()
        if isinstance(tok, str) and tok in _PRECEDENCE[level]:
            cur.next()
            rhs = _parse_binary(cur, level + 1)
            lhs = BinOp(tok, lhs, rhs)
        else:
            return lhs


def _parse_unary(cur: _Cursor) -> Expr:
    tok = cur.peek()
    if isinstance(tok, str) and tok in _UNARY_OPS:
        cur.next()
        return UnOp(tok, _parse_unary(cur))
    if tok == "*":
        return _parse_deref(cur)
    return _parse_postfix(cur)


def _parse_deref(cur: _Cursor) -> Deref:
    cur.expect("*")
    space = None
    size = None
    tok = cur.peek()
    if isinstance(tok, SlaspecGroup) and tok.kind == "bracket":
        cur.next()
        space = "".join(str(x) for x in tok.items).strip()
    if cur.peek() == ":":
        cur.next()
        size_tok = cur.next()
        size = _parse_int(size_tok) if _is_int_literal(size_tok) else None
    addr = _parse_unary(cur)
    return Deref(space, size, addr)


def _parse_postfix(cur: _Cursor) -> Expr:
    expr = _parse_primary(cur)
    while True:
        tok = cur.peek()
        if tok == ":":
            nxt = cur.peek(1)
            if _is_int_literal(nxt):
                cur.next()
                cur.next()
                expr = Sized(expr, _parse_int(nxt))
                continue
            break
        if isinstance(tok, SlaspecGroup) and tok.kind == "bracket":
            cur.next()
            parts = _split_args(list(tok.items))
            if len(parts) == 2:
                lsb = _parse_int(parts[0][0]) if parts[0] and _is_int_literal(parts[0][0]) else 0
                nbits = _parse_int(parts[1][0]) if parts[1] and _is_int_literal(parts[1][0]) else 0
                expr = BitRange(expr, lsb, nbits)
                continue
            break
        break
    return expr


def _parse_primary(cur: _Cursor) -> Expr:
    tok = cur.next()
    if tok is None:
        raise PcodeSyntaxError("unexpected end of expression")
    if isinstance(tok, SlaspecGroup):
        if tok.kind == "paren":
            return parse_expr(list(tok.items))
        if tok.kind == "bracket":
            # Indirect target used as a bare primary, e.g. inside `[rs]`.
            return Indirect(parse_expr(list(tok.items)))
        raise PcodeSyntaxError(f"unexpected group {tok.kind!r} in expression")
    if tok == "<":
        name = cur.next()
        cur.expect(">")
        return LabelRef(str(name))
    if _is_int_literal(tok):
        return IntLit(_parse_int(tok))
    if isinstance(tok, str) and (tok[0].isalpha() or tok[0] in "_."):
        nxt = cur.peek()
        if isinstance(nxt, SlaspecGroup) and nxt.kind == "paren":
            cur.next()
            arg_groups = _split_args(list(nxt.items))
            args = tuple(parse_expr(g) for g in arg_groups)
            return Call(tok, args)
        return Ident(tok)
    raise PcodeSyntaxError(f"unexpected token in expression: {tok!r}")


def _split_statements(items: list[Any]) -> list[list[Any]]:
    stmts: list[list[Any]] = []
    current: list[Any] = []
    for item in items:
        if item == ";":
            if current:
                stmts.append(current)
            current = []
        else:
            current.append(item)
    if current:
        stmts.append(current)
    return stmts


def _find_top_level(items: list[Any], text: str) -> int:
    for i, item in enumerate(items):
        if item == text:
            return i
    return -1


def _parse_target(cur: _Cursor) -> Expr:
    tok = cur.peek()
    if isinstance(tok, SlaspecGroup) and tok.kind == "bracket":
        cur.next()
        return Indirect(parse_expr(list(tok.items)))
    if tok == "<":
        cur.next()
        name = cur.next()
        cur.expect(">")
        return LabelRef(str(name))
    cur.next()
    return Ident(str(tok))


def _parse_statement(items: list[Any]) -> Stmt:
    head = items[0] if items else None

    if head == "local":
        name = items[1]
        size = None
        if len(items) > 2 and items[2] == ":":
            size = _parse_int(items[3])
        return LocalDecl(str(name), size)

    if head == "<":
        name = items[1]
        return Label(str(name))

    if head == "if":
        assert isinstance(items[1], SlaspecGroup) and items[1].kind == "paren"
        cond = parse_expr(list(items[1].items))
        rest = items[2:]
        if rest and rest[0] == "goto":
            cur = _Cursor(rest[1:])
            target = _parse_target(cur)
            return If(cond, target)
        raise PcodeSyntaxError("SLEIGH 'if' must be followed by 'goto'")

    if head == "goto":
        cur = _Cursor(items[1:])
        return Goto(_parse_target(cur))

    if head == "call":
        cur = _Cursor(items[1:])
        return CallStmt(_parse_target(cur))

    if head == "return":
        if len(items) > 1:
            cur = _Cursor(items[1:])
            return Return(_parse_target(cur))
        return Return(None)

    if head == "build":
        return Build(str(items[1]))

    if head == "crossbuild":
        cur = _Cursor(items[1:])
        varnode = _parse_binary(cur, 0)
        cur.expect(",")
        table = cur.next()
        return CrossBuild(varnode, str(table))

    if head == "export":
        return Export(parse_expr(items[1:]))

    if head == "*":
        eq = _find_top_level(items, "=")
        if eq == -1:
            raise PcodeSyntaxError("store missing '='")
        cur = _Cursor(items[:eq])
        deref = _parse_deref(cur)
        value = parse_expr(items[eq + 1:])
        return StoreAssign(deref, value)

    eq = _find_top_level(items, "=")
    if eq != -1:
        target = _parse_lvalue(items[:eq])
        value = parse_expr(items[eq + 1:])
        return Assign(target, value)

    return ExprStmt(parse_expr(items))


def _parse_lvalue(items: list[Any]) -> Expr:
    cur = _Cursor(items)
    name = cur.next()
    expr: Expr = Ident(str(name))
    if cur.peek() == ":":
        cur.next()
        size = cur.next()
        expr = Sized(expr, _parse_int(size))
    if isinstance(cur.peek(), SlaspecGroup) and cur.peek().kind == "bracket":
        grp = cur.next()
        parts = _split_args(list(grp.items))
        if len(parts) == 2:
            lsb = _parse_int(parts[0][0])
            nbits = _parse_int(parts[1][0])
            expr = BitRange(expr, lsb, nbits)
    if not cur.at_end():
        raise PcodeSyntaxError(f"unexpected tokens in lvalue: {items!r}")
    return expr


def parse_statements(group: SlaspecGroup | list[Any] | None) -> list[Stmt]:
    """Parse a ``{...}`` semantic body or ``[...]`` disassembly-action body."""
    if group is None:
        return []
    items = list(group.items) if isinstance(group, SlaspecGroup) else list(group)
    return [_parse_statement(stmt_items) for stmt_items in _split_statements(items)]


__all__ = [
    "IntLit", "Ident", "Sized", "BitRange", "UnOp", "BinOp", "Call", "Deref",
    "LabelRef", "Indirect", "Expr",
    "LocalDecl", "Label", "Assign", "StoreAssign", "ExprStmt", "If", "Goto",
    "CallStmt", "Return", "Build", "CrossBuild", "Export", "Stmt",
    "PcodeSyntaxError", "parse_expr", "parse_statements",
]