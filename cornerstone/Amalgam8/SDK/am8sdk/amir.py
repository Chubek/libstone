"""AMIR: the Amalgam8 portable IR (a JSON mirror of the C++ ``Unit``).

See ../../docs/adapter.md section 2 and SDK/docs/AMIR.md for the schema.
This module only loads and structurally validates AMIR; rendering lives in
``engine.py``.
"""

import json
import pathlib

AMIR_VERSION = "1.0"

DECL_KINDS = frozenset({
    "constant", "alias", "record", "enum", "function", "variable",
    "external", "raw_c", "raw_cpp",
})
STMT_KINDS = frozenset({
    "block", "local", "assign", "branch", "loop", "return",
    "expression", "opaque",
})
EXPR_KINDS = frozenset({
    "name", "number", "string", "call", "unary", "binary",
    "field", "ptr_field", "index", "opaque",
})
TYPE_KINDS = frozenset({"named", "pointer", "array", "function", "opaque"})

# Placeholders allowed in target templates (docs/adapter.md 3.1).
KNOWN_KEYS = frozenset("""
name NAME text value type ret params fields cases init body raw
signature indent nl sep prefix op lhs rhs operand callee args
target field index cond then else items statements exprs expr0
expr1 member ptr_member true_lit false_lit null_lit comment
lbrace rbrace block_open block_close block_colon else_kw inner extent
""".split())


class AmirError(ValueError):
    """Raised when an AMIR document is malformed."""


def _check(condition, message, problems):
    if not condition:
        problems.append(message)


def validate_expr(expr, where, problems):
    if not isinstance(expr, dict):
        problems.append(f"{where}: expression must be an object")
        return
    _check(expr.get("kind") in EXPR_KINDS,
           f"{where}: unknown expr kind {expr.get('kind')!r}", problems)
    for i, child in enumerate(expr.get("children", [])):
        validate_expr(child, f"{where}.children[{i}]", problems)


def validate_type(type_, where, problems):
    if type_ is None:
        return
    if not isinstance(type_, dict):
        problems.append(f"{where}: type must be an object or null")
        return
    _check(type_.get("kind") in TYPE_KINDS,
           f"{where}: unknown type kind {type_.get('kind')!r}", problems)
    for i, child in enumerate(type_.get("children", [])):
        validate_type(child, f"{where}.children[{i}]", problems)


def validate_stmt(stmt, where, problems):
    if not isinstance(stmt, dict):
        problems.append(f"{where}: statement must be an object")
        return
    _check(stmt.get("kind") in STMT_KINDS,
           f"{where}: unknown stmt kind {stmt.get('kind')!r}", problems)
    validate_type(stmt.get("type"), f"{where}.type", problems)
    for i, e in enumerate(stmt.get("expressions", [])):
        validate_expr(e, f"{where}.expressions[{i}]", problems)
    for i, c in enumerate(stmt.get("children", [])):
        validate_stmt(c, f"{where}.children[{i}]", problems)


def validate_decl(decl, where, problems):
    if not isinstance(decl, dict):
        problems.append(f"{where}: declaration must be an object")
        return
    _check(decl.get("kind") in DECL_KINDS,
           f"{where}: unknown decl kind {decl.get('kind')!r}", problems)
    _check(decl.get("kind") in ("raw_c", "raw_cpp") or bool(decl.get("name")),
           f"{where}: declaration is missing a name", problems)
    validate_type(decl.get("type"), f"{where}.type", problems)
    for i, p in enumerate(decl.get("parameters", [])):
        validate_type(p.get("type"), f"{where}.parameters[{i}].type", problems)
    for i, pair in enumerate(decl.get("enumerators", [])):
        if pair.get("value") is not None:
            validate_expr(pair["value"], f"{where}.enumerators[{i}].value", problems)
    if decl.get("initializer") is not None:
        validate_expr(decl["initializer"], f"{where}.initializer", problems)
    if decl.get("body") is not None:
        validate_stmt(decl["body"], f"{where}.body", problems)


def validate_amir(obj):
    """Return a list of structural problems (empty means valid)."""
    problems = []
    if not isinstance(obj, dict):
        return ["amir: document must be an object"]
    if obj.get("source_semantics") == "functional-v1":
        from .functional import Compiler
        try:
            Compiler().emit(obj)
        except (AmirError, RecursionError) as exc:
            return [str(exc)]
        return []
    _check(obj.get("amir") == AMIR_VERSION,
           f"amir: expected version {AMIR_VERSION!r}, got {obj.get('amir')!r}", problems)
    _check(bool(obj.get("name")), "amir: missing 'name'", problems)
    _check(obj.get("mode") in ("api", "cli"),
           f"amir: bad mode {obj.get('mode')!r}", problems)
    decls = obj.get("declarations")
    if not isinstance(decls, list):
        problems.append("amir: 'declarations' must be a list")
    else:
        for i, d in enumerate(decls):
            validate_decl(d, f"declarations[{i}]", problems)
    return problems


def load_amir(source):
    """Load AMIR from a path, a JSON string, or an already-decoded dict.

    Raises :class:`AmirError` on structural problems.
    """
    if isinstance(source, dict):
        obj = source
    elif isinstance(source, (str, bytes)) and not _looks_like_json(source):
        obj = json.loads(pathlib.Path(source).read_text(encoding="utf-8"))
    elif isinstance(source, (str, bytes)):
        obj = json.loads(source)
    else:
        obj = json.loads(pathlib.Path(str(source)).read_text(encoding="utf-8"))
    problems = validate_amir(obj)
    if problems:
        raise AmirError("invalid AMIR:\n  " + "\n  ".join(problems))
    return obj


def _looks_like_json(text):
    if isinstance(text, bytes):
        text = text.decode("utf-8", "ignore")
    stripped = text.lstrip()
    return stripped.startswith("{") or stripped.startswith("[")


def empty_amir(name="unit"):
    """A minimal valid AMIR skeleton."""
    return {
        "amir": AMIR_VERSION,
        "name": name,
        "mode": "api",
        "entry": None,
        "dependencies": [],
        "declarations": [],
    }


def escape_string(value):
    """C-style escaping shared by all targets (docs/adapter.md 3.1)."""
    out = []
    for ch in value:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        else:
            out.append(ch)
    return "".join(out)
