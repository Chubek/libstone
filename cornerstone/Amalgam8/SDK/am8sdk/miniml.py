"""A small ML-shaped source frontend for the exact-int profile."""

import re
from bisect import bisect_right
from typing import NamedTuple

from .amir import AmirError, empty_amir

_TOKEN = re.compile(r"[a-z_][A-Za-z0-9_]*|[0-9]+|;;|<=|>=|<>|&&|\|\||[()+*/:=<>-]")
_NAME = re.compile(r"[a-z_][A-Za-z0-9_]*\Z")
_KEYWORDS = {"let", "type", "mod", "not", "true", "false", "rec", "if", "then", "else", "in"}
_OPERATORS = {
    "||": (1, "||"), "&&": (2, "&&"),
    "=": (3, "=="), "<>": (3, "!="), "<": (3, "<"), ">": (3, ">"),
    "<=": (3, "<="), ">=": (3, ">="),
    "+": (4, "+"), "-": (4, "-"), "*": (5, "*"), "/": (5, "/"), "mod": (5, "%"),
}


class Token(NamedTuple):
    text: str
    offset: int


def parse_miniml(source, filename="<MiniML>"):
    """Parse non-recursive value definitions and named scalar type aliases."""
    lines = [0] + [i + 1 for i, c in enumerate(source) if c == "\n"]

    def span(token):
        line = bisect_right(lines, token.offset)
        return dict(file=str(filename), line=line, column=token.offset - lines[line - 1] + 1)

    def error(offset, message):
        where = span(Token("", offset))
        return AmirError(f"{filename}:{where['line']}:{where['column']}: {message}")

    tokens = []
    pos = 0
    while pos < len(source):
        if source[pos].isspace():
            pos += 1
            continue
        if source.startswith("(*", pos):
            start, depth = pos, 1
            pos += 2
            while depth and pos < len(source):
                if source.startswith("(*", pos):
                    depth += 1
                    pos += 2
                elif source.startswith("*)", pos):
                    depth -= 1
                    pos += 2
                else:
                    pos += 1
            if depth:
                raise error(start, "unterminated comment")
            continue
        match = _TOKEN.match(source, pos)
        if not match:
            raise error(pos, f"unexpected character {source[pos]!r}")
        tokens.append(Token(match[0], pos))
        pos = match.end()
    tokens.append(Token("", len(source)))
    i = 0

    def peek():
        return tokens[i].text

    def take():
        nonlocal i
        token = tokens[i]
        if token.text:
            i += 1
        return token

    def need(spelling):
        token = take()
        if token.text != spelling:
            raise error(token.offset, f"expected {spelling!r}, got {token.text or 'end of input'!r}")

    def name():
        token = take()
        if _NAME.fullmatch(token.text) is None or token.text in _KEYWORDS or token.text == "_":
            raise error(token.offset, "expected a lowercase identifier")
        return token.text

    def parse_type():
        return {"kind": "named", "name": name()}

    def expression(minimum=1):
        token = take()
        t = token.text
        if t in ("+", "-", "not"):
            expr = dict(kind="unary", text={"not": "!"}.get(t, t),
                        children=[expression(6)], span=span(token))
        elif t == "(":
            expr = expression()
            need(")")
        elif t and t[0].isdigit():
            expr = dict(kind="number", text=t, span=span(token))
        elif _NAME.fullmatch(t) and t != "_" and (t not in _KEYWORDS or t in ("true", "false")):
            expr = dict(kind="name", text=t, span=span(token))
        else:
            raise error(token.offset, f"expected an expression, got {t or 'end of input'!r}")
        while peek() in _OPERATORS and _OPERATORS[peek()][0] >= minimum:
            op = take()
            precedence, operator = _OPERATORS[op.text]
            rhs = expression(precedence + 1)
            expr = dict(kind="binary", text=operator, children=[expr, rhs], span=span(op))
        return expr

    unit = empty_amir("miniml")
    unit["source_semantics"] = "exact-int"
    try:
        while peek():
            token = take()
            if token.text == "let":
                n = name()
                typ = None
                if peek() == ":":
                    take()
                    typ = parse_type()
                need("=")
                unit["declarations"].append(dict(
                    kind="constant", name=n, type=typ, initializer=expression(), span=span(token),
                ))
            elif token.text == "type":
                n = name()
                need("=")
                unit["declarations"].append(dict(kind="alias", name=n, type=parse_type(), span=span(token)))
            else:
                raise error(token.offset, "expected 'let' or 'type'")
            if peek() == ";;":
                take()
            elif peek() not in ("let", "type", ""):
                raise error(tokens[i].offset, "expected ';;', a new declaration, or end of input")
    except RecursionError as exc:
        raise error(tokens[i].offset, "expression nesting is too deep") from exc
    return unit
