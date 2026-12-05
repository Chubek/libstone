"""A deliberately small front-end for the *structured subset* of the Amalgam8
S-expression DSL (docs/adapter.md section 6, SDK/docs/AMIR.md).

It parses ``(library NAME FORM...)`` into AMIR. Staging, macros, imports and
native forms are out of scope; the full-fidelity front-end is the C++ compiler.
The goal is an end-to-end, dependency-free demonstration of the adapter:

    .am8 source --parse_am8--> AMIR --adapt--> any target language
"""

import re
from .amir import empty_amir

_INTEGER = re.compile(r"^-?\d+$")
_OPERATORS = frozenset({
    "+", "-", "*", "/", "%", "==", "!=", "<", ">", "<=", ">=",
    "&&", "||", "&", "|", "^", "!", "~", "<<", ">>",
})


class ParseError(ValueError):
    pass


# -- S-expression reader ----------------------------------------------------
def _tokenize(source):
    tokens, i, n = [], 0, len(source)
    while i < n:
        c = source[i]
        if c == ";":
            while i < n and source[i] != "\n":
                i += 1
        elif c in " \t\r\n":
            i += 1
        elif c in "()":
            tokens.append(c)
            i += 1
        elif c == '"':
            i += 1
            buf = []
            while i < n and source[i] != '"':
                if source[i] == "\\" and i + 1 < n:
                    nxt = source[i + 1]
                    buf.append({"n": "\n", "r": "\r", "t": "\t"}.get(nxt, nxt))
                    i += 2
                else:
                    buf.append(source[i])
                    i += 1
            if i >= n:
                raise ParseError("unterminated string literal")
            i += 1
            tokens.append(("str", "".join(buf)))
        else:
            j = i
            while j < n and source[j] not in " \t\r\n();\"":
                j += 1
            tokens.append(("atom", source[i:j]))
            i = j
    return tokens


def _read(tokens, pos):
    if pos >= len(tokens):
        raise ParseError("unexpected end of input")
    tok = tokens[pos]
    if tok == "(":
        items, pos = [], pos + 1
        while pos < len(tokens) and tokens[pos] != ")":
            node, pos = _read(tokens, pos)
            items.append(node)
        if pos >= len(tokens):
            raise ParseError("missing ')'")
        return items, pos + 1
    if tok == ")":
        raise ParseError("unexpected ')'")
    return tok, pos + 1  # ('atom'|'str', text)


def _is_atom(node, text=None):
    return (isinstance(node, tuple) and node[0] == "atom" and
            (text is None or node[1] == text))


def _text(node):
    if isinstance(node, tuple):
        return node[1]
    raise ParseError(f"expected an atom/string, got a list: {node!r}")


def _head(node):
    if isinstance(node, list) and node and isinstance(node[0], tuple) and node[0][0] == "atom":
        return node[0][1]
    return None


# -- structured types -------------------------------------------------------
def _type(node):
    if isinstance(node, tuple):
        name = node[1]
        if "*" in name and node[0] == "str":
            return {"kind": "opaque", "name": name, "is_const": False,
                    "is_volatile": False, "extent": 0, "children": []}
        return {"kind": "named", "name": name, "is_const": False,
                "is_volatile": False, "extent": 0, "children": []}
    if not isinstance(node, list) or not node:
        raise ParseError(f"bad type: {node!r}")
    head = _head(node)
    if head is None:
        raise ParseError(f"bad structured type head: {node!r}")
    base = {"kind": "named", "name": "", "is_const": False,
            "is_volatile": False, "extent": 0, "children": []}
    if head in ("ptr", "const", "volatile"):
        inner = _type(node[1])
        if head == "ptr":
            return {"kind": "pointer", "name": "", "is_const": False,
                    "is_volatile": False, "extent": 0, "children": [inner]}
        out = dict(inner)
        out["is_const" if head == "const" else "is_volatile"] = True
        return out
    if head == "array":
        return {"kind": "array", "name": "", "is_const": False,
                "is_volatile": False, "extent": int(_text(node[2])),
                "children": [_type(node[1])]}
    if head == "function":
        result = _type(node[1])
        param_types = [_type(p) for p in (node[2] if len(node) > 2 else [])]
        return {"kind": "function", "name": "", "is_const": False,
                "is_volatile": False, "extent": 0,
                "children": [result] + param_types}
    # A quoted compound scalar like "unsigned long".
    name = _text(node[0])
    return {"kind": "named", "name": name, "is_const": False,
            "is_volatile": False, "extent": 0, "children": []}


# -- expressions ------------------------------------------------------------
def _expr(node):
    if isinstance(node, tuple):
        text = node[1]
        if node[0] == "str" or not _INTEGER.match(text):
            return {"kind": "name" if node[0] == "atom" else "string",
                    "text": text, "children": []}
        return {"kind": "number", "text": text, "children": []}
    if not isinstance(node, list) or not node:
        raise ParseError(f"bad expression: {node!r}")
    head = _head(node)
    if head in _OPERATORS:
        args = [_expr(a) for a in node[1:]]
        kind = "unary" if len(args) == 1 else "binary"
        return {"kind": kind, "text": head, "children": args}
    if head == "call":
        callee = _text(node[1])
        return {"kind": "call", "text": callee,
                "children": [_expr(a) for a in node[2:]]}
    if head == "string":
        return {"kind": "string", "text": _text(node[1]), "children": []}
    if head in ("field", "ptr-field", "index"):
        kind = {"field": "field", "ptr-field": "ptr_field", "index": "index"}[head]
        children = [_expr(node[1])]
        text = ""
        if head == "index":
            children.append(_expr(node[2]))
        else:
            text = _text(node[2])
        return {"kind": kind, "text": text, "children": children}
    if head == "raw":
        return {"kind": "opaque", "text": _text(node[1]), "children": []}
    # Fallback: treat a list whose head is a name as a call.
    if head:
        return {"kind": "call", "text": head,
                "children": [_expr(a) for a in node[1:]]}
    raise ParseError(f"unsupported expression: {node!r}")


# -- statements -------------------------------------------------------------
def _stmt(node):
    if not isinstance(node, list) or not node:
        raise ParseError(f"bad statement: {node!r}")
    head = _head(node)
    result = {"kind": "block", "text": "", "type": None,
              "expressions": [], "children": []}
    if head == "block":
        result["kind"] = "block"
        result["children"] = [_stmt(c) for c in node[1:]]
    elif head == "let":
        result["kind"] = "local"
        result["type"] = _type(node[1])
        result["text"] = _text(node[2])
        if len(node) > 3:
            result["expressions"] = [_expr(node[3])]
    elif head == "set":
        result["kind"] = "assign"
        result["expressions"] = [_expr(node[1]), _expr(node[2])]
    elif head == "if":
        result["kind"] = "branch"
        result["expressions"] = [_expr(node[1])]
        result["children"] = [_stmt(node[2])]
        if len(node) > 3:
            result["children"].append(_stmt(node[3]))
    elif head == "while":
        result["kind"] = "loop"
        result["expressions"] = [_expr(node[1])]
        result["children"] = [_stmt(node[2])]
    elif head == "return":
        result["kind"] = "return"
        if len(node) > 1:
            result["expressions"] = [_expr(node[1])]
    elif head == "expr":
        result["kind"] = "expression"
        result["expressions"] = [_expr(node[1])]
    elif head == "raw":
        result["kind"] = "opaque"
        result["text"] = _text(node[1])
    else:
        raise ParseError(f"unsupported statement: {head!r}")
    return result


# -- declarations -----------------------------------------------------------
def _parameters(node):
    out = []
    for p in node if isinstance(node, list) else []:
        if isinstance(p, list) and len(p) >= 2:
            out.append({"type": _type(p[0]), "name": _text(p[1])})
    return out


def _decl(node):
    head = _head(node)
    base = {"kind": "constant", "name": "", "type": None, "parameters": [],
            "enumerators": [], "initializer": None, "body": None, "raw": "",
            "exported": True}
    if head == "type":
        base.update(kind="alias", name=_text(node[1]), type=_type(node[2]))
    elif head == "record":
        base.update(kind="record", name=_text(node[1]),
                    parameters=_parameters(node[2]))
    elif head == "enum":
        enums = []
        for item in (node[2] if isinstance(node[2], list) else []):
            if isinstance(item, list):
                enums.append({"name": _text(item[0]),
                              "value": _expr(item[1]) if len(item) > 1 else None})
            else:
                enums.append({"name": _text(item), "value": None})
        base.update(kind="enum", name=_text(node[1]), enumerators=enums)
    elif head == "fn":
        base.update(kind="function", type=_type(node[1]), name=_text(node[2]),
                    parameters=_parameters(node[3]),
                    body=_stmt(node[4]) if len(node) > 4 else None)
    elif head == "var":
        base.update(kind="variable", type=_type(node[1]), name=_text(node[2]),
                    initializer=_expr(node[3]) if len(node) > 3 else None)
    elif head == "extern":
        base.update(kind="external", type=_type(node[1]), name=_text(node[2]),
                    parameters=_parameters(node[3]))
    elif head == "def":
        base.update(kind="constant", name=_text(node[1]),
                    initializer=_expr(node[2]) if len(node) > 2 else None)
    elif head in ("c", "cpp"):
        base.update(kind="raw_c" if head == "c" else "raw_cpp",
                    raw=_text(node[1]))
    else:
        raise ParseError(f"unsupported top-level form: {head!r}")
    return base


def parse_am8(source):
    """Parse a structured-subset ``.am8`` source string into an AMIR dict."""
    tokens = _tokenize(source)
    forms, pos = [], 0
    while pos < len(tokens):
        node, pos = _read(tokens, pos)
        forms.append(node)
    roots = [f for f in forms if isinstance(f, list) and _head(f) in ("library", "module")]
    if len(roots) != 1:
        raise ParseError("expected exactly one (library ...) or (module ...) form")
    root = roots[0]
    name = _text(root[1])
    amir = empty_amir(name)
    for form in root[2:]:
        if not isinstance(form, list):
            continue
        if _head(form) == "cli":
            amir["mode"] = "cli"
            amir["entry"] = _text(form[1])
            continue
        amir["declarations"].append(_decl(form))
    return amir
