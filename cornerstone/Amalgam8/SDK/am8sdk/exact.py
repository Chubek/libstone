"""Semantic lowering for the Node exact-int profile (not C integer lowering)."""

import re

from .amir import AmirError, validate_amir

_IDENTIFIER = re.compile(r"[A-Za-z_][A-Za-z_0-9]*\Z")
_DECIMAL = re.compile(r"-?[0-9]+\Z")
_ARITHMETIC = {"+", "-", "*", "/", "%"}
_ORDERED = {"<", "<=", ">", ">="}
_EQUALITY = {"==", "!="}
_LOGICAL = {"&&", "||"}


def lower_exact_int(amir, target):
    """Check closed Int/Bool definitions; lower Ints to JavaScript BigInts.

    Exact integer division truncates toward zero, and % is the corresponding
    remainder; both throw on zero. This function rejects rather than guesses
    at C pointer, fixed-width arithmetic, FFI, and runtime representations.
    """
    if target.data["id"] not in ("Node", "JavaScript") or "exact-int" not in target.data.get("semantic_profiles", []):
        raise AmirError("the exact-int profile currently requires the Node target or JavaScript target declaring exact-int")
    if target.data["identifier"]["style"] != "verbatim":
        raise AmirError("the exact-int profile requires verbatim Node identifiers")
    try:
        problems = validate_amir(amir)
        if problems:
            raise AmirError("invalid AMIR:\n  " + "\n  ".join(problems))
        return _lower(amir, target)
    except (AttributeError, TypeError, RecursionError) as error:
        raise AmirError("malformed or excessively nested exact-int AMIR") from error


def _lower(amir, target):
    def fail(where, message):
        raise AmirError(f"{where}: {message}")

    if amir.get("mode") != "api" or amir.get("entry") is not None or amir.get("entry_raw"):
        fail("unit", "exact-int supports API modules only")
    if amir.get("dependencies"):
        fail("unit", "external dependencies are unsupported by exact-int")
    marker = amir.get("source_semantics")
    if marker not in (None, "exact-int"):
        fail("unit", f"source semantics {marker!r} cannot lower as exact-int")

    aliases = {"int": "int", "bool": "bool"}
    bindings = {}
    reserved = set(target.data["identifier"].get("reserved", []))

    def locate(where, node):
        span = node.get("span")
        if isinstance(span, dict) and all(k in span for k in ("file", "line", "column")):
            return f"{span['file']}:{span['line']}:{span['column']} ({where})"
        return where

    def declared_type(typ, where):
        if not typ or typ["kind"] != "named" or typ.get("children") or (
            typ.get("is_const") or typ.get("is_volatile")
        ):
            fail(where, "only unqualified named scalar types are supported")
        name = typ.get("name")
        if name not in aliases:
            fail(where, f"unsupported type {name!r}")
        return aliases[name]

    def expect(where, actual, expected):
        if actual != expected:
            fail(where, f"expected {expected}, got {actual}")

    def lower_expr(expr, where):
        kind = expr["kind"]
        located = locate(where, expr)
        op = expr.get("text", "")
        args = expr.get("children", [])
        arity = {"name": 0, "number": 0, "unary": 1, "binary": 2}.get(kind)
        if arity is None:
            fail(located, f"unsupported expression {kind!r}")
        if len(args) != arity:
            fail(located, f"{kind} requires exactly {arity} operand(s)")
        if not isinstance(op, str):
            fail(located, "expression text must be a string")
        if kind == "name":
            if op in ("true", "false"):
                return "bool", {"kind": "name", "text": op}
            if op not in bindings:
                fail(located, f"unbound value {op!r}")
            return bindings[op], {"kind": "name", "text": op}
        if kind == "number":
            if _DECIMAL.fullmatch(op) is None:
                fail(located, f"unsupported integer literal {op!r}; use decimal digits")
            negative = op.startswith("-")
            digits = op.lstrip("-").lstrip("0") or "0"
            numeral = ("-" if negative and digits != "0" else "") + digits
            return "int", {"kind": "number", "text": numeral + "n"}

        operands = [lower_expr(e, f"{where}.children[{i}]") for i, e in enumerate(args)]
        types = [item[0] for item in operands]
        if kind == "unary" and op in ("-", "!"):
            result = "int" if op == "-" else "bool"
            expect(located, types[0], result)
        elif kind == "unary" and op == "+":
            expect(located, types[0], "int")
            return operands[0]  # unary + on JavaScript BigInt would throw
        elif kind == "binary" and op in _ARITHMETIC | _ORDERED:
            for operand_type in types:
                expect(located, operand_type, "int")
            result = "int" if op in _ARITHMETIC else "bool"
        elif kind == "binary" and op in _EQUALITY:
            expect(located, types[1], types[0])
            result = "bool"
        elif kind == "binary" and op in _LOGICAL:
            for operand_type in types:
                expect(located, operand_type, "bool")
            result = "bool"
        else:
            fail(located, f"unsupported {kind} operator {op!r}")
        return result, dict(kind=kind, text=op, children=[item[1] for item in operands])

    declarations = []
    for i, decl in enumerate(amir["declarations"]):
        kind, name = decl["kind"], decl.get("name", "")
        path = f"declarations[{i}] ({name})"
        where = locate(path, decl)
        if kind not in ("alias", "constant"):
            fail(where, f"unsupported declaration {kind!r}")
        if not isinstance(name, str) or _IDENTIFIER.fullmatch(name) is None:
            fail(where, "invalid binding name")
        if any(decl.get(k) for k in ("body", "parameters", "enumerators", "raw")):
            fail(where, "unexpected declaration payload")
        if kind == "alias":
            if name in aliases:
                fail(where, f"duplicate type {name!r}")
            if decl.get("initializer") is not None:
                fail(where, "type aliases cannot have an initializer")
            aliases[name] = declared_type(decl.get("type"), where)
            continue  # explicit, justified erasure after resolving the alias
        if name in reserved or name in ("true", "false", "null"):
            fail(where, f"name {name!r} is reserved by the Node target")
        if name in bindings:
            fail(where, f"duplicate value {name!r}")
        if decl.get("initializer") is None:
            fail(where, "a constant requires an initializer")
        if not decl.get("exported", True):
            fail(where, "private declarations are not yet supported")
        infer, value = lower_expr(decl["initializer"], path + ".initializer")
        if decl.get("type") is not None:
            expect(where, infer, declared_type(decl["type"], where))
        bindings[name] = infer
        declarations.append(dict(kind="constant", name=name, initializer=value))
    return dict(amir, name="exact_int_module", declarations=declarations)
