"""Lexer and parser for the preprocessed SLEIGH language.

The lexer mirrors the combined ANTLR lexer vocabulary in
``sleigh-grammar/*.g``.  The parser mirrors the top level of
``SleighParser.g`` while preserving the lossless ``SlaspecGroup``
representation used by :mod:`domsleigh.slaspec`.
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Iterable

from sly import Lexer

_KEYWORDS = {
    "alignment": "KEY_ALIGNMENT",
    "attach": "KEY_ATTACH",
    "big": "KEY_BIG",
    "bitrange": "KEY_BITRANGE",
    "build": "KEY_BUILD",
    "call": "KEY_CALL",
    "context": "KEY_CONTEXT",
    "crossbuild": "KEY_CROSSBUILD",
    "dec": "KEY_DEC",
    "default": "KEY_DEFAULT",
    "define": "KEY_DEFINE",
    "endian": "KEY_ENDIAN",
    "export": "KEY_EXPORT",
    "goto": "KEY_GOTO",
    "hex": "KEY_HEX",
    "little": "KEY_LITTLE",
    "local": "KEY_LOCAL",
    "macro": "KEY_MACRO",
    "names": "KEY_NAMES",
    "noflow": "KEY_NOFLOW",
    "offset": "KEY_OFFSET",
    "pcodeop": "KEY_PCODEOP",
    "return": "KEY_RETURN",
    "signed": "KEY_SIGNED",
    "size": "KEY_SIZE",
    "space": "KEY_SPACE",
    "token": "KEY_TOKEN",
    "type": "KEY_TYPE",
    "unimpl": "KEY_UNIMPL",
    "values": "KEY_VALUES",
    "variables": "KEY_VARIABLES",
    "wordsize": "KEY_WORDSIZE",
    "with": "RES_WITH",
}


class SlaspecLexer(Lexer):
    """Lexer for the combined BaseLexer/DisplayLexer/SemanticLexer vocabulary."""

    tokens = {
        IDENTIFIER, DEC_INT, HEX_INT, BIN_INT, QSTRING,
        PP_POSITION,
        LBRACE, RBRACE, LBRACKET, RBRACKET, LPAREN, RPAREN,
        ELLIPSIS, UNDERSCORE, COLON, COMMA, EXCLAIM, TILDE, SEMI,
        ASSIGN, EQUAL, NOTEQUAL, LESS, GREAT, LESSEQUAL, GREATEQUAL,
        BOOL_OR, BOOL_XOR, BOOL_AND, PIPE, CARET, AMPERSAND,
        LEFT, RIGHT, PLUS, MINUS, ASTERISK, SLASH, PERCENT,
        SPEC_OR, SPEC_AND, SPEC_XOR,
        DISPCHAR,
        FEQUAL, FNOTEQUAL, FLESS, FGREAT, FLESSEQUAL, FGREATEQUAL,
        FPLUS, FMINUS, FMULT, FDIV,
        SLESS, SGREAT, SLESSEQUAL, SGREATEQUAL,
        SRIGHT, SDIV, SREM,
        KEY_ALIGNMENT, KEY_ATTACH, KEY_BIG, KEY_BITRANGE, KEY_BUILD,
        KEY_CALL, KEY_CONTEXT, KEY_CROSSBUILD, KEY_DEC, KEY_DEFAULT,
        KEY_DEFINE, KEY_ENDIAN, KEY_EXPORT, KEY_GOTO, KEY_HEX,
        KEY_LITTLE, KEY_LOCAL, KEY_MACRO, KEY_NAMES, KEY_NOFLOW,
        KEY_OFFSET, KEY_PCODEOP, KEY_RETURN, KEY_SIGNED, KEY_SIZE,
        KEY_SPACE, KEY_TOKEN, KEY_TYPE, KEY_UNIMPL, KEY_VALUES,
        KEY_VARIABLES, KEY_WORDSIZE,
        RES_WITH, RES_IS, RES_IF,
    }

    # A token value is matched before the generic identifier rule.  Each
    # value is remapped to the exact ANTLR token name by the SLY lexer.
    for _pair in {
        "alignment": "KEY_ALIGNMENT", "attach": "KEY_ATTACH",
        "big": "KEY_BIG", "bitrange": "KEY_BITRANGE",
        "build": "KEY_BUILD", "call": "KEY_CALL",
        "context": "KEY_CONTEXT", "crossbuild": "KEY_CROSSBUILD",
        "dec": "KEY_DEC", "default": "KEY_DEFAULT",
        "define": "KEY_DEFINE", "endian": "KEY_ENDIAN",
        "export": "KEY_EXPORT", "goto": "KEY_GOTO", "hex": "KEY_HEX",
        "little": "KEY_LITTLE", "local": "KEY_LOCAL",
        "macro": "KEY_MACRO", "names": "KEY_NAMES",
        "noflow": "KEY_NOFLOW", "offset": "KEY_OFFSET",
        "pcodeop": "KEY_PCODEOP", "return": "KEY_RETURN",
        "signed": "KEY_SIGNED", "size": "KEY_SIZE",
        "space": "KEY_SPACE", "token": "KEY_TOKEN",
        "type": "KEY_TYPE", "unimpl": "KEY_UNIMPL",
        "values": "KEY_VALUES", "variables": "KEY_VARIABLES",
        "wordsize": "KEY_WORDSIZE", "with": "RES_WITH",
        "is": "RES_IS", "if": "RES_IF",
    }.items():
        IDENTIFIER[_pair[0]] = _pair[1]

    # Preprocessor directives emitted by Ghidra's sleigh-preprocess script.
    PP_POSITION = r"\x08[^\x08\n]*\x08"

    IDENTIFIER = r"[A-Za-z_.][A-Za-z0-9_.]*"
    RES_WITH = r"with\b"
    RES_IS = r"is\b"
    RES_IF = r"if\b"
    HEX_INT = r"0[xX][0-9a-fA-F]+"
    BIN_INT = r"0[bB][01]+"
    DEC_INT = r"[0-9]+(?![xXbB])"
    QSTRING = r'"(?:\\.|[^"\\])*"'

    @_(r"[ \t\r\n]+")
    def WS(self, token):
        self.lineno += token.value.count("\n")
        pass

    @_(r"(?:\A|(?<=\n))[ \t]*#[^\r\n]*")
    def LINECOMMENT(self, token):
        self.lineno += token.value.count("\n")
        pass

    @_(r"\.\.\.")
    def ELLIPSIS(self, token):
        return token

    @_(r"f==|f!=|f<=|f>=|f<|f>")
    def FLOAT_COMPARISON(self, token):
        token.type = {
            "f==": "FEQUAL", "f!=": "FNOTEQUAL", "f<": "FLESS",
            "f>": "FGREAT", "f<=": "FLESSEQUAL", "f>=": "FGREATEQUAL",
        }[token.value]
        return token

    @_(r"s>>|s<=|s>=|s<|s>|s/|s%")
    def SIGNED_OPERATOR(self, token):
        token.type = {
            "s>>": "SRIGHT", "s<": "SLESS", "s>": "SGREAT",
            "s<=": "SLESSEQUAL", "s>=": "SGREATEQUAL", "s/": "SDIV",
            "s%": "SREM",
        }[token.value]
        return token

    @_(r"f[+\-*/]")
    def FLOAT_OPERATOR(self, token):
        token.type = {
            "f+": "FPLUS", "f-": "FMINUS", "f*": "FMULT", "f/": "FDIV",
        }[token.value]
        return token

    @_(r"\$or|\$and|\$xor")
    def SPEC_OPERATOR(self, token):
        token.type = {
            "$or": "SPEC_OR", "$and": "SPEC_AND", "$xor": "SPEC_XOR",
        }[token.value]
        return token

    @_(r"==|!=|<=|>=|<<|>>|\|\||&&|\^\^")
    def MULTI_OPERATOR(self, token):
        token.type = {
            "==": "EQUAL", "!=": "NOTEQUAL", "<=": "LESSEQUAL",
            ">=": "GREATEQUAL", "<<": "LEFT", ">>": "RIGHT",
            "||": "BOOL_OR", "&&": "BOOL_AND", "^^": "BOOL_XOR",
        }[token.value]
        return token

    LBRACE = r"\{"
    RBRACE = r"\}"
    LBRACKET = r"\["
    RBRACKET = r"\]"
    LPAREN = r"\("
    RPAREN = r"\)"
    UNDERSCORE = r"_"
    COLON = r":"
    COMMA = r","
    EXCLAIM = r"!"
    TILDE = r"~"
    SEMI = r";"
    ASSIGN = r"="
    LESS = r"<"
    GREAT = r">"
    PIPE = r"\|"
    CARET = r"\^"
    AMPERSAND = r"&"
    PLUS = r"\+"
    MINUS = r"-"
    ASTERISK = r"\*"
    SLASH = r"/"
    PERCENT = r"%"
    DISPCHAR = r"[@?$#]"

    def error(self, token):
        raise SyntaxError(
            f"unexpected character {token.value[0]!r} at line {token.lineno}"
        )


@dataclass(frozen=True)
class SlaspecGroup:
    kind: str
    items: tuple[Any, ...]


class SlaspecParser:
    """Parse a token stream into lossless, top-level SLEIGH units."""

    def __init__(self, *, lexer: SlaspecLexer | None = None):
        self.lexer = lexer or SlaspecLexer()

    def parse(self, source: str | Iterable[Any]) -> list[list[Any]]:
        """Parse source text or an iterable of SLY tokens."""
        if isinstance(source, str):
            tokens = list(self.lexer.tokenize(source))
        else:
            tokens = list(source)
        return parse_tokens(tokens)


_OPEN_TO_CLOSE = {
    "LPAREN": "RPAREN",
    "LBRACKET": "RBRACKET",
    "LBRACE": "RBRACE",
}
_GROUP_KIND = {
    "LPAREN": "paren",
    "LBRACKET": "bracket",
    "LBRACE": "brace",
}

_TERMINAL_TYPES = set(_OPEN_TO_CLOSE) | set(_OPEN_TO_CLOSE.values())
_ATOMIC_TYPES = _TERMINAL_TYPES | set(SlaspecLexer.tokens) | {
    "IDENTIFIER", "KEYWORD", "RES_WITH", "RES_IS", "RES_IF",
    "DEC_INT", "HEX_INT", "BIN_INT", "QSTRING", "PP_POSITION",
    "ELLIPSIS", "UNDERSCORE", "COLON", "COMMA", "EXCLAIM", "TILDE",
    "SEMI", "ASSIGN", "EQUAL", "NOTEQUAL", "LESS", "GREAT",
    "LESSEQUAL", "GREATEQUAL", "BOOL_OR", "BOOL_XOR", "BOOL_AND",
    "PIPE", "CARET", "AMPERSAND", "LEFT", "RIGHT", "PLUS", "MINUS",
    "ASTERISK", "SLASH", "PERCENT", "SPEC_OR", "SPEC_AND", "SPEC_XOR",
    "DISPCHAR", "FEQUAL", "FNOTEQUAL", "FLESS", "FGREAT",
    "FLESSEQUAL", "FGREATEQUAL", "FPLUS", "FMINUS", "FMULT", "FDIV",
    "SLESS", "SGREAT", "SLESSEQUAL", "SGREATEQUAL", "SRIGHT", "SDIV",
    "SREM",
}


def _token_text(token: Any) -> str:
    value = token.value
    if token.type == "HEX_INT":
        return value.lower()
    if token.type == "QSTRING":
        return value[1:-1]
    if token.type == "PP_POSITION":
        return value[1:-1]
    return str(value)


def _require_type(token: Any, expected: str) -> None:
    if token.type != expected:
        raise SyntaxError(
            f"expected {expected}, got {token.type} {token.value!r} "
            f"at line {token.lineno}"
        )


def _parse_group(tokens: list[Any], index: int) -> tuple[SlaspecGroup, int]:
    if index >= len(tokens):
        raise SyntaxError("unexpected end of SLEIGH source in a group")
    opening = tokens[index].type
    if opening not in _OPEN_TO_CLOSE:
        raise SyntaxError(
            f"expected opening delimiter at line {tokens[index].lineno}"
        )
    closing = _OPEN_TO_CLOSE[opening]
    index += 1
    items: list[Any] = []
    while index < len(tokens):
        token = tokens[index]
        token_type = token.type
        if token_type == closing:
            return SlaspecGroup(_GROUP_KIND[opening], tuple(items)), index + 1
        if token_type in _OPEN_TO_CLOSE:
            group, index = _parse_group(tokens, index)
            items.append(group)
            continue
        if token_type not in _ATOMIC_TYPES:
            raise SyntaxError(
                f"unexpected {token_type} {token.value!r} at line {token.lineno}"
            )
        items.append(";" if token_type == "SEMI" else _token_text(token))
        index += 1
    raise SyntaxError(f"unclosed {opening} beginning at line {tokens[index - 1].lineno}")


def _parse_brace_block(tokens: list[Any], index: int) -> tuple[SlaspecGroup, int]:
    """Consume a ``{ ... }`` block by brace depth only.

    ``withblock`` contains a constructor-like list where display print pieces
    may include unmatched parentheses/brackets.  SleighParser.g delegates those
    pieces to DisplayParser, so the outer ``with`` consumer must not validate
    non-brace delimiters while finding the matching block close.
    """
    if index >= len(tokens) or tokens[index].type != "LBRACE":
        raise SyntaxError("expected with-block opening brace")
    start_line = tokens[index].lineno
    depth = 0
    items: list[Any] = []
    while index < len(tokens):
        token = tokens[index]
        token_type = token.type
        if token_type == "LBRACE":
            depth += 1
            if depth > 1:
                items.append(_token_text(token))
        elif token_type == "RBRACE":
            depth -= 1
            if depth == 0:
                return SlaspecGroup("brace", tuple(items)), index + 1
            items.append(_token_text(token))
        else:
            items.append(";" if token_type == "SEMI" else _token_text(token))
        index += 1
    raise SyntaxError(f"unclosed LBRACE beginning at line {start_line}")


def _parse_definition(tokens: list[Any], index: int) -> tuple[list[Any], int]:
    """Parse a SleighParser ``definition`` and its terminating semicolon."""
    length = len(tokens)
    items: list[Any] = []
    while index < length:
        token = tokens[index]
        token_type = token.type
        if token_type == "SEMI":
            return items, index + 1
        if token_type in _OPEN_TO_CLOSE:
            group, index = _parse_group(tokens, index)
            items.append(group)
            continue
        if token_type in _TERMINAL_TYPES or token_type not in _ATOMIC_TYPES:
            raise SyntaxError(
                f"unexpected {token_type} {token.value!r} at line {token.lineno}"
            )
        items.append(_token_text(token))
        index += 1
    raise SyntaxError("unterminated SLEIGH definition")


def _parse_until_semantic_body(tokens: list[Any], index: int) -> tuple[list[Any], int]:
    """Parse a macro/constructor through its grammar semantic body."""
    length = len(tokens)
    items: list[Any] = []
    seen_is = False
    while index < length:
        token = tokens[index]
        token_type = token.type
        if token_type == "LBRACE" and seen_is:
            group, index = _parse_group(tokens, index)
            items.append(group)
            return items, index
        if token_type == "SEMI" and seen_is:
            has_continuation_brace = False
            lookahead = index + 1
            while lookahead < length:
                lookahead_type = tokens[lookahead].type
                if lookahead_type == "LBRACE":
                    has_continuation_brace = True
                    break
                if lookahead_type in {"RES_IS", "KEY_DEFINE", "KEY_MACRO", "RES_WITH"}:
                    break
                lookahead += 1
            items.append(";")
            if not has_continuation_brace:
                return items, index + 1
            index += 1
            continue
        if token_type in _OPEN_TO_CLOSE:
            if seen_is:
                group, index = _parse_group(tokens, index)
                items.append(group)
                continue
            items.append(_token_text(token))
            index += 1
            continue
        if token_type in _TERMINAL_TYPES:
            items.append(_token_text(token))
            index += 1
            continue
        if token_type not in _ATOMIC_TYPES:
            raise SyntaxError(
                f"unexpected {token_type} {token.value!r} at line {token.lineno}"
            )
        if token_type == "RES_IS":
            seen_is = True
        if token_type == "KEY_UNIMPL" and seen_is:
            items.append(_token_text(token))
            return items, index + 1
        items.append(_token_text(token))
        index += 1
    raise SyntaxError("unterminated SLEIGH constructor-like construct")


def _parse_macro(tokens: list[Any], index: int) -> tuple[list[Any], int]:
    """Parse ``macrodef``: KEY_MACRO identifier '(' arguments ')' semanticbody."""
    length = len(tokens)
    items: list[Any] = []
    while index < length:
        token = tokens[index]
        token_type = token.type
        if token_type in _OPEN_TO_CLOSE:
            if token_type == "LBRACE":
                group, index = _parse_group(tokens, index)
                items.append(group)
                return items, index
            group, index = _parse_group(tokens, index)
            items.append(group)
            continue
        if token_type in _TERMINAL_TYPES:
            raise SyntaxError(
                f"unexpected {token_type} {token.value!r} at line {token.lineno}"
            )
        if token_type not in _ATOMIC_TYPES:
            raise SyntaxError(
                f"unexpected {token_type} {token.value!r} at line {token.lineno}"
            )
        items.append(_token_text(token))
        index += 1
    raise SyntaxError("unterminated SLEIGH macro")


def _parse_withblock(tokens: list[Any], index: int) -> tuple[list[Any], int]:
    """Parse ``withblock`` as defined by SleighParser.g."""
    length = len(tokens)
    header: list[str] = []
    while index < length:
        token = tokens[index]
        token_type = token.type
        if token_type == "LBRACE":
            index += 1
            depth = 1
            body: list[str] = []
            while index < length:
                body_token = tokens[index]
                body_type = body_token.type
                if body_type == "LBRACE":
                    depth += 1
                    body.append(str(body_token.value))
                elif body_type == "RBRACE":
                    depth -= 1
                    if depth == 0:
                        return [
                            "with",
                            " ".join(header[1:]).strip(),
                            " ".join(body).strip(),
                        ], index + 1
                    body.append(str(body_token.value))
                else:
                    body.append(";" if body_type == "SEMI" else str(body_token.value))
                index += 1
            raise SyntaxError(f"unclosed LBRACE beginning at line {token.lineno}")
        if token_type in _OPEN_TO_CLOSE:
            group, index = _parse_group(tokens, index)
            header.append(str(group))
            continue
        if token_type in _TERMINAL_TYPES:
            raise SyntaxError(
                f"unexpected {token_type} {token.value!r} at line {token.lineno}"
            )
        if token_type not in _ATOMIC_TYPES:
            raise SyntaxError(
                f"unexpected {token_type} {token.value!r} at line {token.lineno}"
            )
        header.append(_token_text(token))
        index += 1
    raise SyntaxError("unterminated SLEIGH with block")


def _parse_unit(tokens: list[Any], index: int) -> tuple[list[Any], int]:
    """Parse one top-level grammar unit."""
    if index >= len(tokens):
        raise SyntaxError("unexpected end of SLEIGH source")
    token = tokens[index]
    if token.type == "KEY_DEFINE":
        return _parse_definition(tokens, index)
    if token.type == "KEY_MACRO":
        return _parse_macro(tokens, index)
    if token.type == "RES_WITH":
        return _parse_withblock(tokens, index)
    return _parse_until_semantic_body(tokens, index)


def parse_tokens(tokens: list[Any]) -> list[list[Any]]:
    """Parse grammar units from a token stream, rejecting trailing garbage."""
    units: list[list[Any]] = []
    index = 0
    length = len(tokens)
    while index < length:
        unit, index = _parse_unit(tokens, index)
        if unit:
            units.append(unit)
    return units


def parse_units(source: str) -> list[list[Any]]:
    """Tokenize and parse source into lossless top-level SLEIGH units."""
    return SlaspecParser().parse(SlaspecLexer().tokenize(source))


def flatten(value: Any) -> str:
    """Render a parsed unit losslessly enough for downstream consumption."""
    if isinstance(value, SlaspecGroup):
        opening, closing = {
            "paren": ("(", ")"), "bracket": ("[", "]"), "brace": ("{", "}")
        }[value.kind]
        return opening + " ".join(flatten(item) for item in value.items) + closing
    return str(value)


def words(unit: list[Any]) -> list[str]:
    return [flatten(item) for item in unit]


def group(unit: list[Any], kind: str) -> SlaspecGroup | None:
    return next(
        item for item in unit
        if isinstance(item, SlaspecGroup) and item.kind == kind
    ) if any(isinstance(item, SlaspecGroup) and item.kind == kind for item in unit) else None


def groups(unit: list[Any], kind: str) -> list[SlaspecGroup]:
    return [
        item for item in unit
        if isinstance(item, SlaspecGroup) and item.kind == kind
    ]


def parse_attributes(values: list[str]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for index, value in enumerate(values):
        if index + 2 < len(values) and values[index + 1] == "=":
            result[value.lower()] = values[index + 2]
    return result


__all__ = [
    "SlaspecLexer", "SlaspecParser", "SlaspecGroup", "parse_units",
    "parse_tokens", "flatten", "words", "group", "groups", "parse_attributes",
]
