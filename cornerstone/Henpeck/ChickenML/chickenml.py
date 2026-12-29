#!/usr/bin/env python3
"""Bounded, typed SML metalanguage over the Shiba30 standardml profile.

This module interprets the profile's actual AST. Unsupported SML constructs are
rejected, never passed to a native compiler or another parser.

Presentation filters use Python Unicode strings: String.size and
String.substring count Unicode code points, while the host input limit is in
UTF-8 bytes.
"""
from __future__ import annotations

import argparse
import dataclasses as dc
import os
from pathlib import Path
import resource
import subprocess
import sys
import tempfile

MAX_SOURCE = 262144
MAX_TREE = 16 * 1024 * 1024
MAX_NODES = 40000
MAX_DEPTH = 96
MAX_FUEL = 200000
MAX_VALUE = 1000000
MAX_INT = (1 << 63) - 1
MIN_INT = -(1 << 63)
PROFILE = Path(__file__).resolve().parents[2] / "Shiba30/languages/standardml/parser.sh"
PLAN_ATOMS = ("auto", "intro", "introForall", "split", "left", "right", "assumption",
              "refl", "finite", "bvDecide", "linarith", "noop")
PLAN_ARITY = dict.fromkeys(PLAN_ATOMS, 0) | {
    "thenAll": 2, "thenPair": 3, "first": 2, "complete": 1, "cases": 2, "repeat": 1,
}


class Error(Exception):
    pass


def require(ok, message):
    if not ok:
        raise Error(message)


class Budget:
    def __init__(self, fuel=MAX_FUEL):
        require(type(fuel) is int and 0 < fuel <= MAX_FUEL, "invalid fuel")
        self.fuel = fuel
        self.calls = 0

    def tick(self, count=1, depth=0):
        self.fuel -= count
        require(self.fuel >= 0 and depth <= MAX_DEPTH, "ChickenML resource limit")


@dc.dataclass(frozen=True)
class Node:
    kind: str
    begin: int
    end: int
    text: str
    children: tuple[Node, ...]


def decode_tree(data: bytes, source: bytes) -> Node:
    """Decode the profile's canonical postorder AST and CST, with exact spans."""
    require(len(source) <= MAX_SOURCE, "ChickenML source byte limit")
    require(len(data) <= MAX_TREE, "Shiba30 tree byte limit")
    lines = iter(data.splitlines())
    require(next(lines, None) == b"SHIBA30-TREE/1", "Shiba30 tree version mismatch")
    first = next(lines, None)
    if first and first.startswith(b"ERROR\t"):
        fields = first.split(b"\t")
        require(len(fields) == 3, "malformed frontend diagnostic")
        try:
            offset = int(fields[1]); diagnostic = bytes.fromhex(fields[2].decode()).decode()
        except (ValueError, UnicodeError) as exc:
            raise Error("malformed frontend diagnostic") from exc
        require(0 <= offset <= len(source) and next(lines, None) is None, "invalid frontend diagnostic")
        raise Error(f"Shiba30 syntax error at byte {offset}: {diagnostic}")

    try:
        source.decode("utf-8")
    except UnicodeError as exc:
        raise Error("invalid UTF-8 frontend source") from exc

    def boundary(offset):
        return offset == len(source) or (source[offset] & 0xC0) != 0x80

    def section(marker):
        require(marker in (b"AST", b"CST"), "missing Shiba30 tree section")
        nodes, parents, depths = [], [], []
        for line in lines:
            fields = line.split(b"\t")
            if fields[0] == b"R":
                require(len(fields) == 2 and fields[1] == str(len(nodes) - 1).encode(), "invalid Shiba30 root")
                require(bool(nodes) and parents[-1] == 0 and all(p == 1 for p in parents[:-1]), "non-tree frontend projection")
                root = nodes[-1]
                require(root.kind == "source_file" and root.begin == 0 and root.end == len(source), "invalid Shiba30 source root")
                return root
            require(len(fields) == 6 and fields[0] == b"N" and len(nodes) < MAX_NODES,
                    "invalid Shiba30 node record")
            try:
                kind = fields[1].decode("ascii")
                begin, end = int(fields[2]), int(fields[3])
                require(0 <= begin <= end <= len(source) and 0 < len(kind) <= 64
                        and boundary(begin) and boundary(end), "invalid frontend span")
                require(fields[4] == b"-" or bytes.fromhex(fields[4].decode()) == source[begin:end],
                        "frontend source slice mismatch")
                ids = [] if fields[5] == b"-" else [int(i) for i in fields[5].split(b",")]
                require(len(ids) <= MAX_NODES and all(0 <= i < len(nodes) for i in ids), "invalid child reference")
                prev = begin
                for i in ids:
                    require(prev <= nodes[i].begin <= nodes[i].end <= end and parents[i] == 0, "invalid child span or reuse")
                    parents[i] += 1
                    prev = nodes[i].end
                depth = 1 + max((depths[i] for i in ids), default=0)
                require(depth <= MAX_DEPTH, "Shiba30 tree depth limit")
                # Avoid copying overlapping full source text for every node.
                text = "" if ids else source[begin:end].decode("utf-8")
                nodes.append(Node(kind, begin, end, text, tuple(nodes[i] for i in ids)))
                parents.append(0); depths.append(depth)
            except (ValueError, UnicodeError) as exc:
                raise Error("invalid Shiba30 wire encoding") from exc
        raise Error("truncated Shiba30 tree")

    require(first == b"AST", "expected Shiba30 AST")
    ast = section(first)
    require(next(lines, None) == b"CST", "expected Shiba30 CST")
    section(b"CST")
    require(next(lines, None) is None, "trailing frontend records")
    return ast


def frontend(source: bytes, parser: Path = PROFILE) -> Node:
    require(isinstance(source, bytes) and len(source) <= MAX_SOURCE, "ChickenML source byte limit")
    require(parser.is_file() and os.access(parser, os.X_OK), f"Shiba30 standardml parser unavailable: {parser}")
    # The parser is the trusted installed Shiba30 profile executable or its
    # launcher, never an executable named by a ChickenML program.
    def child_limits():
        resource.setrlimit(resource.RLIMIT_FSIZE, (MAX_TREE, MAX_TREE))
        resource.setrlimit(resource.RLIMIT_CPU, (15, 15))
    try:
        with tempfile.TemporaryFile() as output, tempfile.TemporaryFile() as errors:
            result = subprocess.run([str(parser.resolve())], input=source, stdout=output, stderr=errors,
                                    timeout=20, check=False, preexec_fn=child_limits)
            output.seek(0); errors.seek(0)
            if result.returncode:
                raise Error("Shiba30 frontend failed: " + errors.read(2048).decode("utf-8", "replace"))
            return decode_tree(output.read(MAX_TREE + 1), source)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise Error(f"Shiba30 frontend unavailable: {exc}") from exc


# Lower named SML grammar nodes to the executable ChickenML subset. Unlike
# guessing precedence from raw source, this resolves the surface app_exp and
# app_pat sequences which are explicitly retained by the Shiba30 frontend.
INFIX = {"*": (7, False), "div": (7, False), "mod": (7, False),
         "+": (6, False), "-": (6, False), "^": (6, False),
         "::": (5, True), "@": (5, True), "=": (4, False), "<>": (4, False),
         "<": (4, False), "<=": (4, False), ">": (4, False), ">=": (4, False)}


def integer(value):
    require(type(value) is int and MIN_INT <= value <= MAX_INT, "integer overflow")
    return value


def literal(n):
    if n.kind == "integer_scon":
        require(len(n.text) <= 24, "integer text limit")
        sign = -1 if n.text.startswith("~") else 1
        text = n.text.removeprefix("~")
        return integer(sign * int(text, 16 if text.startswith("0x") else 10))
    if n.kind == "string_scon":
        # SML escapes are deliberately decoded here, not Python/JSON eval.
        text, out, i = n.text[1:-1], [], 0
        escapes = {"a": "\a", "b": "\b", "t": "\t", "n": "\n", "v": "\v", "f": "\f", "r": "\r", '"': '"', "\\": "\\"}
        while i < len(text):
            ch = text[i]; i += 1
            if ch != "\\": out.append(ch); continue
            require(i < len(text), "truncated string escape")
            ch = text[i]; i += 1
            if ch in escapes: out.append(escapes[ch])
            elif "0" <= ch <= "9":
                digits = ch + text[i:i+2]; i += 2
                require(len(digits) == 3 and digits.isascii() and digits.isdigit() and int(digits) <= 255,
                        "invalid SML decimal escape")
                out.append(chr(int(digits)))
            elif ch == "u":
                digits = text[i:i+4]; i += 4
                require(len(digits) == 4 and all(c in "0123456789abcdefABCDEF" for c in digits),
                        "invalid SML Unicode escape")
                point = int(digits, 16)
                require(not 0xD800 <= point <= 0xDFFF, "SML Unicode escape is a surrogate")
                out.append(chr(point))
            elif ch == "^":
                require(i < len(text) and "@" <= text[i] <= "_", "invalid SML control escape")
                out.append(chr(ord(text[i])-64)); i += 1
            elif ch.isspace():
                while i < len(text) and text[i].isspace(): i += 1
                require(i < len(text) and text[i] == "\\", "invalid SML string gap")
                i += 1
            else: raise Error("unsupported string escape")
        return "".join(out)
    raise Error(f"unsupported literal {n.kind} at byte {n.begin}")


def ident(n):
    if n.kind == "vid": return n.text
    if n.kind == "longvid": return ".".join(x.text for x in n.children)
    require(n.kind in ("vid_exp", "vid_pat") and len(n.children) == 1, "malformed identifier")
    return ident(n.children[0])


def lower(source, root):
    budget = Budget()
    # Nominal stamps are allocated deterministically from the declaration's
    # source span. The syntax frontend never guesses constructor capitalization.
    constructors, datatypes = {}, {}
    def token_op(n):
        if n.kind != "vid_exp": return False
        # Explicit op escapes the infix role, including whitespace/comments.
        return source[n.begin:n.children[0].begin].strip() != b""
    def operator(n):
        if n.kind == "vid_exp" and not token_op(n):
            name = ident(n)
            if name in INFIX: return name
        return None
    def expr(n, depth=0):
        budget.tick(depth=depth)
        cs, k = n.children, n.kind
        e = lambda c: expr(c, depth+1)
        p = lambda c: pat(c, depth+1)
        d = lambda c: decl(c, depth+1)
        if k == "scon_exp": return ("lit", literal(cs[0]))
        if k == "vid_exp":
            require(not operator(n), f"infix identifier requires op: {ident(n)}")
            return ("id", ident(n))
        if k == "unit_exp": return ("unit",)
        if k == "paren_exp": return e(cs[0])
        if k in ("tuple_exp", "list_exp", "sequence_exp"):
            return (k.removesuffix("_exp"), tuple(map(e, cs)))
        if k == "typed_exp": return ("annot", e(cs[0]), annotation(cs[1], depth+1))
        if k == "app_exp":
            # Split into application terms first (application binds tightest).
            values, ops, current = [], [], None
            def collapse():
                op = ops.pop(); right, left = values.pop(), values.pop()
                values.append(("apply", ("id", op), ("tuple", (left, right))))
            for child in cs:
                op = operator(child)
                if op:
                    require(current is not None, f"missing left operand {op}")
                    values.append(current); current = None
                    prec, rightassoc = INFIX[op]
                    while ops and (INFIX[ops[-1]][0] > prec or (INFIX[ops[-1]][0] == prec and not rightassoc)):
                        collapse()
                    ops.append(op)
                else:
                    value = e(child)
                    current = value if current is None else ("apply", current, value)
            require(current is not None, "missing application operand")
            values.append(current)
            while ops: collapse()
            require(len(values) == 1, "invalid application")
            return values[0]
        if k in ("conj_exp", "disj_exp"):
            return ("if", e(cs[0]), e(cs[1]) if k == "conj_exp" else ("lit", True),
                    ("lit", False) if k == "conj_exp" else e(cs[1]))
        if k == "cond_exp": return ("if", *tuple(map(e, cs)))
        if k == "fn_exp": return ("fn", 1, tuple(((p(c.children[0]),), e(c.children[1])) for c in cs))
        if k == "case_exp": return ("apply", ("fn", 1, tuple(((p(c.children[0]),), e(c.children[1])) for c in cs[1:])), e(cs[0]))
        if k == "let_exp":
            ds = []; es = []; seen_body = False
            for child in cs:
                if child.kind.endswith("_dec") and not seen_body: ds.append(d(child))
                else: seen_body = True; es.append(e(child))
            require(bool(es), "missing let body")
            return ("let", tuple(ds), ("sequence", tuple(es)))
        raise Error(f"unsupported ChickenML expression {k} at byte {n.begin}")

    def pat(n, depth=0):
        budget.tick(depth=depth)
        cs, k = n.children, n.kind
        p = lambda c: pat(c, depth+1)
        if k == "wildcard_pat": return ("wild",)
        if k == "unit_pat": return ("unit",)
        if k == "scon_pat": return ("lit", literal(cs[0]))
        if k == "vid_pat":
            name = ident(n)
            if name in constructors:
                tag, payload = constructors[name]
                require(not payload, "constructor pattern requires a payload")
                return ("constructor", tag, None)
            if name in ("true", "false"): return ("lit", name == "true")
            if name == "nil": return ("list", ())
            require("." not in name and name not in INFIX, "unsupported constructor or infix pattern")
            return ("bind", name)
        if k == "paren_pat": return p(cs[0])
        if k in ("tuple_pat", "list_pat"): return (k.removesuffix("_pat"), tuple(map(p, cs)))
        if k == "typed_pat": return ("annot", p(cs[0]), annotation(cs[1], depth+1))
        if k == "as_pat": return ("as", p(cs[0]), p(cs[1]))
        if k == "app_pat":
            if len(cs) == 2 and cs[0].kind == "vid_pat" and ident(cs[0]) in constructors:
                tag, payload = constructors[ident(cs[0])]
                require(payload, "nullary constructor applied in pattern")
                return ("constructor", tag, p(cs[1]))
            require(len(cs) >= 3 and len(cs) % 2 == 1 and all(c.kind == "vid_pat" and ident(c) == "::" for c in cs[1::2]),
                    "unsupported constructor pattern")
            result = p(cs[-1])
            for c in reversed(cs[:-1:2]): result = ("cons", p(c), result)
            return result
        raise Error(f"unsupported ChickenML pattern {k} at byte {n.begin}")

    def annotation(n, depth, params=None):
        budget.tick(depth=depth)
        cs, k = n.children, n.kind
        if k == "tyvar_ty":
            name = cs[0].text
            require(params is not None and name in params, "unbound datatype type parameter")
            return ("param", params[name])
        if k == "paren_ty": return annotation(cs[0], depth+1, params)
        if k in ("fn_ty", "tuple_ty"): return ("fn" if k == "fn_ty" else "tuple", *tuple(annotation(c, depth+1, params) for c in cs))
        if k == "tycon_ty":
            parts = cs[-1].children
            name = ".".join(x.text for x in parts)
            if name == "list" and len(cs) == 2 and cs[0].kind == "tyseq" and len(cs[0].children) == 1:
                return ("list", annotation(cs[0].children[0], depth+1, params))
            if name in datatypes:
                tag, arity = datatypes[name]
                args = () if len(cs) == 1 else tuple(annotation(c, depth+1, params) for c in cs[0].children)
                require(len(cs) in (1,2) and len(args) == arity, "datatype type argument arity")
                return (tag, *args)
            require(len(cs) == 1 and name in ("bool", "int", "string", "unit", "Henpeck.tactic", "Henpeck.goal"), "unsupported type annotation")
            return (name,)
        raise Error(f"unsupported type annotation {k}")

    def decl(n, depth=0):
        budget.tick(depth=depth)
        cs, k = n.children, n.kind
        if k == "datatype_dec":
            # Module-level (possibly mutually recursive) parametric datatypes.
            # Local generative type escape requires additional module machinery.
            require(depth == 0, "local datatype declaration is unsupported")
            groups, seen_types = [], set()
            for item in cs:
                require(item.kind == "datbind" and item.children, "unsupported datatype declaration")
                fields = list(item.children)
                params = []
                if fields[0].kind == "tyvarseq":
                    params = [x.text for x in fields.pop(0).children]
                require(len(set(params)) == len(params) and all(x.startswith("'") and not x.startswith("''") for x in params), "invalid datatype parameters")
                require(fields and fields[0].kind == "tycon", "invalid datatype name")
                name = fields.pop(0).text
                require(name not in seen_types and name not in ("int","bool","string","unit","list"), "duplicate or reserved datatype")
                seen_types.add(name)
                tag = "adt:" + str(item.begin) + ":" + name
                datatypes[name] = (tag, len(params))
                groups.append((tag, params, fields))
            out, seen_ctors = [], set()
            for tag, params, fields in groups:
                members = []
                for item in fields:
                    require(item.kind == "conbind" and len(item.children) in (1,2) and item.children[0].kind == "vid", "invalid datatype constructor")
                    name = item.children[0].text
                    require(name not in seen_ctors and name not in INFIX and name not in ("true","false","nil"), "duplicate or reserved constructor")
                    seen_ctors.add(name)
                    stamp = tag + ":" + name
                    payload = annotation(item.children[1], depth+1, dict(zip(params,range(len(params))))) if len(item.children)==2 else None
                    constructors[name] = (stamp, payload is not None)
                    members.append((name, stamp, payload))
                require(bool(members), "empty datatype declaration")
                out.append((tag, len(params), tuple(members)))
            return ("datatypes", tuple(out))
        if k == "val_dec":
            bindings, recursive = [], []
            mode = None
            for c in cs:
                require(c.kind == "valbind" and len(c.children) == 2, "unsupported val declaration")
                prefix = source[c.begin:c.children[0].begin].strip()
                require(prefix in (b"",b"rec"), "unsupported val binding modifier")
                if mode is None: mode = prefix == b"rec"
                require(mode or prefix == b"", "mixed recursive value binding")
                pattern, body = pat(c.children[0], depth+1), expr(c.children[1], depth+1)
                if mode:
                    require(pattern[0]=="bind" and body[0]=="fn", "val rec requires a variable and a function")
                    recursive.append((pattern[1],body[1],body[2]))
                else: bindings.append((pattern,body))
            return ("funs",tuple(recursive)) if mode else ("vals", tuple(bindings))
        if k == "fun_dec":
            functions = []
            for c in cs:
                require(c.kind == "fvalbind" and bool(c.children), "unsupported fun declaration")
                name = c.children[0].children[0].text
                require(name and name not in INFIX, "infix fun declarations unsupported")
                require(name not in ("true", "false", "nil") and name not in constructors, "cannot rebind a constructor")
                clauses = []
                for clause in c.children:
                    fields = clause.children
                    require(clause.kind == "fmrule" and fields[0].kind == "vid" and fields[0].text == name and len(fields) >= 3,
                            "invalid function clause")
                    args = fields[1:-1]; body = expr(fields[-1], depth+1)
                    if args[-1].kind.endswith("_ty"):
                        body = ("annot", body, annotation(args[-1], depth+1)); args = args[:-1]
                    require(bool(args), "function must have arguments")
                    clauses.append((tuple(pat(x, depth+1) for x in args), body))
                arity = len(clauses[0][0])
                require(all(len(a) == arity for a, _ in clauses), "inconsistent function arity")
                functions.append((name, arity, tuple(clauses)))
            return ("funs", tuple(functions))
        raise Error(f"unsupported ChickenML declaration {k} at byte {n.begin}")
    try:
        return tuple(map(decl, root.children))
    except (IndexError, ValueError) as exc:
        raise Error("malformed Shiba30 syntax node") from exc

# Hindley-Milner inference for the pure subset, with equality-type constraints.
# Types are immutable terms or variable IDs. Generalization is safe in this
# subset because there are no references, exceptions, IO or foreign effects.
INT, BOOL, STR, UNIT = ("int",), ("bool",), ("string",), ("unit",)
TACTIC, GOAL = ("Henpeck.tactic",), ("Henpeck.goal",)


def fn(a, b): return ("fn", a, b)
def pair(a, b): return ("tuple", a, b)
def listof(a): return ("list", a)


class Infer:
    def __init__(self):
        self.next = 0
        self.sub = {}
        self.eq = set()
        self.constructors = {}
        self.datatype_equality = {}
        self.budget = Budget()

    def fresh(self, eq=False):
        v = self.next; self.next += 1
        self.budget.tick()
        if eq: self.eq.add(v)
        return v

    def prune(self, t, depth=0):
        self.budget.tick(depth=depth)
        if type(t) is int and t in self.sub:
            self.sub[t] = self.prune(self.sub[t], depth+1)
            return self.sub[t]
        return t

    def free(self, t, depth=0):
        self.budget.tick(depth=depth)
        t = self.prune(t)
        if isinstance(t, int): return {t}
        return set().union(*(self.free(c, depth+1) for c in t[1:]))

    def equality(self, t, depth=0):
        self.budget.tick(depth=depth)
        t = self.prune(t)
        if isinstance(t, int): self.eq.add(t)
        else:
            require(t[0] in ("int", "bool", "string", "unit", "tuple", "list") or self.datatype_equality.get(t[0],False), "not an equality type")
            for c in t[1:]: self.equality(c, depth+1)

    def unify(self, a, b, depth=0):
        self.budget.tick(depth=depth)
        a, b = self.prune(a), self.prune(b)
        if a is b or (isinstance(a, int) and a == b): return
        if isinstance(a, int):
            require(a not in self.free(b), "infinite ML type")
            if a in self.eq: self.equality(b)
            self.sub[a] = b; return
        if isinstance(b, int): self.unify(b, a, depth+1); return
        if a[0] != b[0] or len(a) != len(b):
            raise Error(f"ML type mismatch: {self.show(a)} vs {self.show(b)}")
        for x, y in zip(a[1:], b[1:]): self.unify(x, y, depth+1)

    def instantiate(self, scheme):
        variables, t = scheme
        replacements = {v: self.fresh(v in self.eq) for v in variables}
        def visit(t, depth=0):
            self.budget.tick(depth=depth)
            t = self.prune(t)
            return replacements.get(t, t) if isinstance(t, int) else (t[0], *(visit(c, depth+1) for c in t[1:]))
        return visit(t)

    def generalize(self, env, t):
        free = self.free(t)
        for bound, ty in env.values(): free -= self.free(ty) - bound
        return (free, t)

    def show(self, t, depth=0):
        self.budget.tick(depth=depth)
        t = self.prune(t)
        if isinstance(t, int): return ("''" if t in self.eq else "'") + "t" + str(t)
        if t[0] == "fn": return f"({self.show(t[1], depth+1)} -> {self.show(t[2], depth+1)})"
        if t[0] == "tuple": return "(" + " * ".join(self.show(c, depth+1) for c in t[1:]) + ")"
        if t[0] == "list": return self.show(t[1], depth+1) + " list"
        if t[0].startswith("adt:"):
            args = [self.show(x,depth+1) for x in t[1:]]
            prefix = "" if not args else (args[0] if len(args)==1 else "("+", ".join(args)+")")+" "
            return prefix+t[0].split(":")[-1]
        return t[0]

    def pattern(self, p, expected, bindings, depth=0):
        self.budget.tick(depth=depth)
        k = p[0]
        if k == "wild": return
        if k == "constructor":
            require(p[1] in self.constructors,"unknown constructor stamp")
            ty = self.instantiate(self.constructors[p[1]])
            if p[2] is None: self.unify(expected,ty)
            else:
                arg=self.fresh();self.unify(ty,fn(arg,expected))
                self.pattern(p[2],arg,bindings,depth+1)
            return
        if k == "bind":
            require(p[1] not in bindings, f"duplicate pattern variable {p[1]}")
            bindings[p[1]] = expected; return
        if k == "lit": self.unify(expected, value_type(p[1])); return
        if k == "unit": self.unify(expected, UNIT); return
        if k == "annot":
            self.unify(expected, p[2]); self.pattern(p[1], expected, bindings, depth+1); return
        if k == "as":
            self.pattern(p[1], expected, bindings, depth+1); self.pattern(p[2], expected, bindings, depth+1); return
        if k == "tuple":
            types = [self.fresh() for _ in p[1]]; self.unify(expected, ("tuple", *types))
            for sub, t in zip(p[1], types): self.pattern(sub, t, bindings, depth+1)
            return
        if k in ("list", "cons"):
            t = self.fresh(); self.unify(expected, listof(t))
            if k == "list":
                for sub in p[1]: self.pattern(sub, t, bindings, depth+1)
            else:
                self.pattern(p[1], t, bindings, depth+1); self.pattern(p[2], expected, bindings, depth+1)
            return
        raise Error("invalid lowered pattern")

    def function(self, arity, clauses, env, depth):
        args, ret = [self.fresh() for _ in range(arity)], self.fresh()
        for ps, expr in clauses:
            require(len(ps) == arity, "invalid function arity")
            bindings = {}
            for p, arg in zip(ps, args): self.pattern(p, arg, bindings, depth+1)
            local = dict(env); local.update({k: (set(), t) for k, t in bindings.items()})
            self.unify(ret, self.expr(expr, local, depth+1))
        for arg in reversed(args): ret = fn(arg, ret)
        return ret

    def expr(self, e, env, depth=0):
        self.budget.tick(depth=depth)
        k = e[0]
        if k == "lit": return value_type(e[1])
        if k == "unit": return UNIT
        if k == "id":
            require(e[1] in env, f"unbound ML value {e[1]}"); return self.instantiate(env[e[1]])
        if k == "annot": self.unify(self.expr(e[1], env, depth+1), e[2]); return e[2]
        if k == "tuple": return ("tuple", *(self.expr(c, env, depth+1) for c in e[1]))
        if k == "list":
            t = self.fresh()
            for c in e[1]: self.unify(t, self.expr(c, env, depth+1))
            return listof(t)
        if k == "sequence":
            require(bool(e[1]), "empty expression sequence")
            for c in e[1][:-1]: self.expr(c, env, depth+1)
            return self.expr(e[1][-1], env, depth+1)
        if k == "if":
            self.unify(self.expr(e[1], env, depth+1), BOOL)
            t = self.expr(e[2], env, depth+1); self.unify(t, self.expr(e[3], env, depth+1)); return t
        if k == "apply":
            t = self.fresh(); self.unify(self.expr(e[1], env, depth+1), fn(self.expr(e[2], env, depth+1), t)); return t
        if k == "fn": return self.function(e[1], e[2], env, depth+1)
        if k == "let":
            local = self.declarations(e[1], dict(env), depth+1); return self.expr(e[2], local, depth+1)
        raise Error("invalid lowered expression")

    def declarations(self, decls, env, depth=0):
        for dec in decls:
            self.budget.tick(depth=depth)
            bindings = {}
            if dec[0] == "datatypes":
                # Greatest fixed point of admits-equality across recursive
                # declarations. All actual type arguments must be equality types.
                for tag, _, _ in dec[1]: self.datatype_equality[tag]=True
                def admissible(ty, dep=0):
                    self.budget.tick(depth=dep)
                    if ty[0]=="param": return True
                    return (ty[0] in ("int","bool","string","unit","tuple","list") or self.datatype_equality.get(ty[0],False)) and all(admissible(x,dep+1) for x in ty[1:])
                changed=True
                while changed:
                    changed=False
                    for tag,_,members in dec[1]:
                        if self.datatype_equality[tag] and any(ty is not None and not admissible(ty) for _,_,ty in members):
                            self.datatype_equality[tag]=False;changed=True
                for tag,count,members in dec[1]:
                    for name,stamp,payload in members:
                        vs=[self.fresh() for _ in range(count)]
                        def convert(ty,dep=0):
                            self.budget.tick(depth=dep)
                            if ty[0]=="param": return vs[ty[1]]
                            return (ty[0],*(convert(x,dep+1) for x in ty[1:]))
                        result=(tag,*vs)
                        ty=result if payload is None else fn(convert(payload),result)
                        scheme=(set(vs),ty)
                        self.constructors[stamp]=scheme;env[name]=scheme
                continue
            if dec[0] == "vals":
                for pat, expr in dec[1]: self.pattern(pat, self.expr(expr, env, depth+1), bindings, depth+1)
            else:
                local = dict(env)
                for name, _, _ in dec[1]:
                    require(name not in bindings, "duplicate recursive function")
                    bindings[name] = self.fresh(); local[name] = (set(), bindings[name])
                for name, arity, clauses in dec[1]: self.unify(bindings[name], self.function(arity, clauses, local, depth+1))
            env.update({k: self.generalize(env, t) for k, t in bindings.items()})
        return env


def value_type(v):
    if type(v) is int: return INT
    if type(v) is bool: return BOOL
    if type(v) is str: return STR
    raise Error("unknown literal type")


@dc.dataclass(frozen=True)
class Plan:
    op: str
    children: tuple[Plan, ...] = ()
    count: int = 0


@dc.dataclass(frozen=True)
class Goal:
    kind: str
    assumptions: int
    text: str


def bounded_utf8(text, limit, label):
    require(type(text) is str, f"invalid {label}")
    require(len(text) <= limit, f"{label} byte limit")
    try:
        size = len(text.encode("utf-8"))
    except UnicodeError as exc:
        raise Error(f"invalid UTF-8 {label}") from exc
    require(size <= limit, f"{label} byte limit")


def decode_goal_snapshot(data: bytes) -> Goal:
    """Read the bounded CHICKENML-GOAL/1 message emitted by native hosts."""
    require(len(data) <= MAX_SOURCE, "goal snapshot byte limit")
    fields = data.split(b"\n", 3)
    require(len(fields) == 4 and fields[0] == b"CHICKENML-GOAL/1", "native goal protocol mismatch")
    _, kind, count, text = fields
    require(bool(kind) and all(0x20 <= ch <= 0x7e for ch in kind), "invalid goal kind")
    require(0 < len(count) <= 19 and count.isdigit() and (len(count) == 1 or count[0] != ord("0")),
            "invalid assumption count")
    assumptions = int(count)
    require(assumptions <= MAX_INT, "invalid assumption count")
    try:
        return Goal(kind.decode("ascii"), assumptions, text.decode("utf-8"))
    except UnicodeError as exc:
        raise Error("invalid UTF-8 goal snapshot") from exc


@dc.dataclass(frozen=True)
class ListValue:
    items: tuple


@dc.dataclass(frozen=True)
class ConstructorValue:
    stamp: str
    payload: object = None
    has_payload: bool = False


@dc.dataclass(frozen=True)
class Builtin:
    call: object


@dc.dataclass(frozen=True)
class Closure:
    arity: int
    clauses: tuple
    env: dict
    args: tuple = ()


class Runtime:
    def __init__(self, budget): self.budget = budget

    def match(self, p, v, out, depth=0):
        self.budget.tick(depth=depth)
        k = p[0]
        if k == "wild": return True
        if k == "constructor":
            return isinstance(v,ConstructorValue) and v.stamp==p[1] and v.has_payload==(p[2] is not None) and (p[2] is None or self.match(p[2],v.payload,out,depth+1))
        if k == "bind": out[p[1]] = v; return True
        if k == "lit": return structural_equal(p[1], v, self.budget, depth)
        if k == "unit": return v == ()
        if k == "annot": return self.match(p[1], v, out, depth+1)
        if k == "as": return self.match(p[1], v, out, depth+1) and self.match(p[2], v, out, depth+1)
        if k == "tuple":
            return type(v) is tuple and len(v) == len(p[1]) and all(self.match(q, x, out, depth+1) for q, x in zip(p[1], v))
        if k == "list":
            return isinstance(v, ListValue) and len(v.items) == len(p[1]) and all(self.match(q, x, out, depth+1) for q, x in zip(p[1], v.items))
        if k == "cons":
            if not isinstance(v, ListValue) or not v.items: return False
            self.budget.tick(len(v.items))
            return self.match(p[1], v.items[0], out, depth+1) and self.match(p[2], ListValue(v.items[1:]), out, depth+1)
        raise Error("invalid pattern")

    def apply(self, f, x, depth=0):
        self.budget.calls += 1
        try:
            self.budget.tick(depth=max(depth,self.budget.calls))
            return self._apply(f,x,depth)
        finally:
            self.budget.calls -= 1

    def _apply(self, f, x, depth=0):
        if isinstance(f, Builtin): return f.call(x, self.budget)
        require(isinstance(f, Closure), "not a function")
        args = f.args + (x,)
        if len(args) < f.arity: return dc.replace(f, args=args)
        for ps, body in f.clauses:
            bindings = {}
            if all(self.match(p, a, bindings, depth+1) for p, a in zip(ps, args)):
                return self.expr(body, {**f.env, **bindings}, depth+1)
        raise Error("nonexhaustive function or case match")

    def expr(self, e, env, depth=0):
        self.budget.tick(depth=depth)
        k = e[0]
        if k == "lit": return e[1]
        if k == "unit": return ()
        if k == "id": return env[e[1]]
        if k == "annot": return self.expr(e[1], env, depth+1)
        if k in ("tuple", "list"):
            self.budget.tick(len(e[1])); vals = tuple(self.expr(c, env, depth+1) for c in e[1])
            return vals if k == "tuple" else ListValue(vals)
        if k == "sequence":
            for c in e[1]: result = self.expr(c, env, depth+1)
            return result
        if k == "if": return self.expr(e[2] if self.expr(e[1], env, depth+1) else e[3], env, depth+1)
        if k == "apply": return self.apply(self.expr(e[1], env, depth+1), self.expr(e[2], env, depth+1), depth+1)
        if k == "fn": return Closure(e[1], e[2], dict(env))
        if k == "let": return self.expr(e[2], self.declarations(e[1], dict(env), depth+1), depth+1)
        raise Error("invalid lowered expression")

    def declarations(self, decls, env, depth=0):
        for dec in decls:
            self.budget.tick(depth=depth)
            bindings = {}
            if dec[0] == "datatypes":
                for _,_,members in dec[1]:
                    for name,stamp,payload in members:
                        bindings[name]=ConstructorValue(stamp) if payload is None else Builtin(lambda x,b,stamp=stamp:ConstructorValue(stamp,x,True))
            elif dec[0] == "vals":
                for p, expr in dec[1]:
                    require(self.match(p, self.expr(expr, env, depth+1), bindings, depth+1), "nonexhaustive value binding")
            else:
                closure_env = dict(env)
                for name, arity, clauses in dec[1]: bindings[name] = Closure(arity, clauses, closure_env)
                closure_env.update(bindings)
            env.update(bindings)
        return env


def join_strings(parts, separator, budget):
    # Charge for each part even if it is empty, and for all output characters
    # before allocating the result.
    budget.tick(len(parts))
    size = sum(map(len, parts)) + len(separator) * max(0, len(parts) - 1)
    require(size <= MAX_VALUE, "string resource limit")
    budget.tick(size)
    return separator.join(parts)


def substring(args, budget):
    text, start, size = args
    require(0 <= start <= len(text) and 0 <= size <= len(text) - start,
            "String.substring index or length out of range")
    budget.tick(size)
    return text[start:start + size]


def string_predicate(name, test):
    # Basis predicates are curried: the first argument is the pattern.
    def prepare(pattern, budget):
        def matches(text, budget):
            budget.tick(len(pattern) + (len(text) if name == "isSubstring" else 0))
            return test(text, pattern)
        return Builtin(matches)
    return prepare


def structural_equal(x, y, budget, depth=0):
    budget.tick(depth=depth)
    if type(x) is not type(y): return False
    if isinstance(x,ConstructorValue):
        return x.stamp==y.stamp and x.has_payload==y.has_payload and (not x.has_payload or structural_equal(x.payload,y.payload,budget,depth+1))
    if isinstance(x, ListValue): return structural_equal(x.items, y.items, budget, depth+1)
    if isinstance(x, tuple): return len(x) == len(y) and all(structural_equal(a, b, budget, depth+1) for a,b in zip(x,y))
    if isinstance(x, str):
        if len(x) != len(y): return False
        budget.tick(len(x))
    return x == y


def basis(infer):
    types, values = {}, {}
    def entry(name, ty, value, variables=()): types[name] = (set(variables), ty); values[name] = value
    def unary(name, a, b, action, variables=()): entry(name, fn(a,b), Builtin(action), variables)
    def binary(name, a, b, c, action, variables=()): unary(name, pair(a,b), c, lambda x, budget: action(x[0],x[1],budget), variables)
    entry("true", BOOL, True); entry("false", BOOL, False)
    for name, action in (("+", lambda a,b: a+b), ("-", lambda a,b: a-b), ("*", lambda a,b: a*b),
                         ("div", lambda a,b: a//b), ("mod", lambda a,b: a%b)):
        def operate(a,b,budget,action=action):
            try: return integer(action(a,b))
            except ZeroDivisionError as exc: raise Error("division by zero") from exc
        binary(name, INT, INT, INT, operate)
    for name, action in (("<", lambda a,b:a<b), ("<=",lambda a,b:a<=b), (">",lambda a,b:a>b), (">=",lambda a,b:a>=b)):
        binary(name, INT, INT, BOOL, lambda a,b,budget,action=action: action(a,b))
    t = infer.fresh(eq=True)
    binary("=", t,t,BOOL,structural_equal,(t,)); binary("<>",t,t,BOOL,lambda a,b,budget:not structural_equal(a,b,budget),(t,))
    unary("not", BOOL, BOOL, lambda x,budget:not x); unary("~", INT, INT, lambda x,budget:integer(-x))
    binary("^", STR, STR, STR, lambda a,b,budget:join_strings((a,b),"",budget))
    unary("Int.toString", INT, STR, lambda x,budget:str(x).replace("-","~"))
    unary("String.size", STR, INT, lambda x,budget:len(x))
    unary("String.substring", ("tuple", STR, INT, INT), STR, substring)
    unary("String.concat", listof(STR), STR, lambda xs,budget:join_strings(xs.items,"",budget))
    unary("String.concatWith", STR, fn(listof(STR), STR),
          lambda sep,budget:Builtin(lambda xs,budget:join_strings(xs.items,sep,budget)))
    for name, test in (("isPrefix", str.startswith), ("isSuffix", str.endswith),
                       ("isSubstring", str.__contains__)):
        unary("String." + name, STR, fn(STR, BOOL), string_predicate(name, test))
    t = infer.fresh(); entry("nil", listof(t), ListValue(()), (t,))
    def cons(a,b,budget): budget.tick(len(b.items)+1); return ListValue((a,)+b.items)
    def append(a,b,budget): budget.tick(len(a.items)+len(b.items)); return ListValue(a.items+b.items)
    binary("::", t,listof(t),listof(t),cons,(t,)); binary("@",listof(t),listof(t),listof(t),append,(t,))
    unary("List.length",listof(t),INT,lambda x,budget:len(x.items),(t,))
    unary("List.null",listof(t),BOOL,lambda x,budget:not x.items,(t,))
    u=infer.fresh()
    def list_map(f,budget):
        def run(xs,budget):
            runtime=Runtime(budget);budget.tick(len(xs.items))
            return ListValue(tuple(runtime.apply(f,x) for x in xs.items))
        return Builtin(run)
    unary("List.map",fn(t,u),fn(listof(t),listof(u)),list_map,(t,u))
    def list_filter(f,budget):
        def run(xs,budget):
            runtime=Runtime(budget);budget.tick(len(xs.items))
            return ListValue(tuple(x for x in xs.items if runtime.apply(f,x)))
        return Builtin(run)
    unary("List.filter",fn(t,BOOL),fn(listof(t),listof(t)),list_filter,(t,))
    def folding(f,right):
        def initial(z,budget):
            def run(xs,budget):
                runtime=Runtime(budget);acc=z;budget.tick(len(xs.items))
                for x in (reversed(xs.items) if right else xs.items): acc=runtime.apply(f,(x,acc))
                return acc
            return Builtin(run)
        return Builtin(initial)
    unary("List.foldl",fn(pair(t,u),u),fn(u,fn(listof(t),u)),lambda f,b:folding(f,False),(t,u))
    unary("List.foldr",fn(pair(t,u),u),fn(u,fn(listof(t),u)),lambda f,b:folding(f,True),(t,u))
    unary("List.rev",listof(t),listof(t),lambda x,b:(b.tick(len(x.items)) or ListValue(x.items[::-1])),(t,))

    for name in PLAN_ATOMS:
        entry("Henpeck." + name, TACTIC, Plan(name))
    binary("Henpeck.thenAll",TACTIC,TACTIC,TACTIC,lambda a,b,budget:Plan("thenAll", (a,b)))
    unary("Henpeck.thenPair", ("tuple", TACTIC, TACTIC, TACTIC), TACTIC,
          lambda plans, budget: Plan("thenPair", plans))
    binary("Henpeck.first",TACTIC,TACTIC,TACTIC,lambda a,b,budget:Plan("first", (a,b)))
    unary("Henpeck.complete", TACTIC, TACTIC, lambda plan, budget: Plan("complete", (plan,)))
    binary("Henpeck.cases",TACTIC,TACTIC,TACTIC,lambda a,b,budget:Plan("cases", (a,b)))
    def repeat(n,t,budget): require(0 <= n <= 256,"repeat count out of range"); return Plan("repeat", (t,),n)
    binary("Henpeck.repeat",INT,TACTIC,TACTIC,repeat)
    unary("Henpeck.goalKind",GOAL,STR,lambda x,budget:x.kind)
    unary("Henpeck.assumptionCount",GOAL,INT,lambda x,budget:x.assumptions)
    unary("Henpeck.goalText",GOAL,STR,lambda x,budget:x.text)
    return types, values


def plan_wire(plan):
    lines = ["CHICKENML-PLAN/1"]
    budget = Budget(4096)
    def walk(p, depth):
        budget.tick(depth=depth)
        require(isinstance(p, Plan) and type(p.op) is str and p.op in PLAN_ARITY, "invalid tactic opcode")
        require(isinstance(p.children, tuple) and len(p.children) == PLAN_ARITY[p.op], "invalid tactic arity")
        require(type(p.count) is int and (0 <= p.count <= 256 if p.op == "repeat" else p.count == 0),
                "invalid tactic repeat count")
        lines.append(p.op + (f" {p.count}" if p.op == "repeat" else ""))
        for child in p.children: walk(child, depth+1)
    walk(plan, 1)
    return "\n".join(lines) + "\n"


def run(source: bytes, parser: Path = PROFILE, *, goal: Goal | None = None, filter_text: str | None = None, entry="main", fuel=MAX_FUEL):
    require(goal is None or filter_text is None, "goal and filter modes are exclusive")
    if goal is not None:
        require(isinstance(goal, Goal) and type(goal.assumptions) is int and 0 <= goal.assumptions <= MAX_INT,
                "invalid goal snapshot")
        bounded_utf8(goal.kind, MAX_SOURCE, "goal kind")
        bounded_utf8(goal.text, MAX_SOURCE, "goal text")
    if filter_text is not None:
        bounded_utf8(filter_text, MAX_SOURCE, "filter text")
    runtime = Runtime(Budget(fuel))
    ast = frontend(source, parser)
    declarations = lower(source, ast)
    infer = Infer()
    types, values = basis(infer)
    typenames = infer.declarations(declarations, types)
    require(entry in typenames, f"missing entry value: {entry}")
    ty = infer.instantiate(typenames[entry])
    if goal is not None:
        # A caller requesting proof generation fixes the exact type: a tactic
        # or a function from an immutable snapshot of the original goal.
        t = infer.prune(ty)
        if t != TACTIC: infer.unify(t, fn(GOAL, TACTIC))
    if filter_text is not None:
        infer.unify(ty, fn(STR, STR))
    env = runtime.declarations(declarations, values)
    value = env[entry]
    if goal is not None and not isinstance(value, Plan): value = runtime.apply(value, goal)
    if goal is not None: require(isinstance(value, Plan), "entry did not return tactic")
    if filter_text is not None:
        value = runtime.apply(value, filter_text)
        require(type(value) is str and len(value) <= MAX_VALUE, "invalid filter result")
    return value, infer.show(ty)


def show_value(v, depth=0, budget=None):
    budget = budget or Budget(4096)
    budget.tick(depth=depth)
    if type(v) is bool: return "true" if v else "false"
    if type(v) is int: return str(v).replace("-","~")
    if type(v) is str:
        import json
        budget.tick(len(v)); return json.dumps(v)
    if isinstance(v,ConstructorValue):
        name=v.stamp.split(":")[-1]
        return name+(" "+show_value(v.payload,depth+1,budget) if v.has_payload else "")
    if isinstance(v, ListValue): return "["+", ".join(show_value(x,depth+1,budget) for x in v.items)+"]"
    if isinstance(v, tuple): return "("+", ".join(show_value(x,depth+1,budget) for x in v)+")"
    if isinstance(v, (Closure,Builtin)): return "<fn>"
    if isinstance(v,Plan): return "<tactic>"
    return "<goal>"


def prove(source: bytes, theory: Path, goal_file: Path, replay: Path,
          parser: Path = PROFILE, *, entry="main", fuel=MAX_FUEL) -> bytes:
    """Evaluate a metalanguage extension using a native goal snapshot and
    independently replay its plan against the exact goal. Return FSP1 bytes.

    Paths to the parser and replay executable are embedding-authorized trusted
    tools. The input SML can neither select those paths nor access the files.
    """
    require(replay.is_file() and os.access(replay, os.X_OK), "ChickenML native replay executable unavailable")
    host = [str(replay.resolve())]
    def command(mode, data, limit):
        def child_limits():
            resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit))
            resource.setrlimit(resource.RLIMIT_CPU, (15, 15))
        try:
            with tempfile.TemporaryFile() as output, tempfile.TemporaryFile() as errors:
                result = subprocess.run(host + [mode, str(theory.resolve()), str(goal_file.resolve())],
                                        input=data, stdout=output, stderr=errors, check=False,
                                        timeout=20, preexec_fn=child_limits)
                output.seek(0); errors.seek(0)
                if result.returncode:
                    raise Error("Native replay failed: " + errors.read(2048).decode("utf-8", "replace"))
                out = output.read(limit+1); require(len(out) <= limit, "native replay output limit")
                return out
        except (OSError, subprocess.TimeoutExpired) as exc:
            raise Error(f"Native replay unavailable: {exc}") from exc
    # Freeze input bytes once: the goal described to ML and the native proof
    # request must refer to identical theory/goal snapshots, even if the
    # caller's original files change during tactic evaluation.
    with tempfile.TemporaryDirectory(prefix="chickenml-proof-") as temporary:
        snapshots = []
        for original, name in ((theory, "theory.fst"), (goal_file, "goal.fsg")):
            with original.open("rb") as stream:
                content = stream.read(MAX_TREE+1)
            require(len(content)<=MAX_TREE, "native snapshot byte limit")
            snapshot = Path(temporary)/name
            snapshot.write_bytes(content)
            snapshots.append(snapshot)
        theory, goal_file = snapshots
        goal = decode_goal_snapshot(command("describe", b"", MAX_SOURCE))
        plan, _ = run(source, parser, goal=goal, entry=entry, fuel=fuel)
        cert = command("prove", plan_wire(plan).encode("ascii"), MAX_TREE)
        require(cert.startswith(b"FSP1;"), "native proof protocol mismatch")
        return cert


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("--parser", type=Path, default=PROFILE, help="trusted Shiba30 standardml profile executable")
    p.add_argument("--entry", default="main")
    p.add_argument("--fuel", type=int, default=MAX_FUEL)
    mode = p.add_mutually_exclusive_group()
    mode.add_argument("--plan", action="store_true", help="emit a candidate plan, not a proof")
    mode.add_argument("--prove", action="store_true", help="emit replay-checked proof certificate")
    mode.add_argument("--snapshot-stdin", action="store_true", help="read native goal snapshot and emit candidate plan")
    mode.add_argument("--filter-stdin", action="store_true", help="apply string-to-string presentation filter")
    p.add_argument("--theory", type=Path, help="native FST theory snapshot")
    p.add_argument("--goal-file", type=Path, help="native HPG1 goal snapshot")
    p.add_argument("--replay", type=Path, default=Path(__file__).resolve().parent / "build/chicken-replay")
    p.add_argument("--goal-kind", default="unknown")
    p.add_argument("--goal-assumptions", type=int, default=0)
    p.add_argument("--goal-text", default="")
    args = p.parse_args()
    try:
        with args.source.open("rb") as f: source = f.read(MAX_SOURCE+1)
        if args.prove:
            require(args.theory is not None and args.goal_file is not None, "--prove requires --theory and --goal-file")
            cert = prove(source, args.theory, args.goal_file, args.replay, args.parser, entry=args.entry, fuel=args.fuel)
            sys.stdout.buffer.write(cert)
            return 0
        if args.filter_stdin:
            incoming = sys.stdin.buffer.read(MAX_SOURCE+1)
            require(len(incoming)<=MAX_SOURCE, "filter text byte limit")
            value, _ = run(source, args.parser, filter_text=incoming.decode("utf-8"), entry=args.entry, fuel=args.fuel)
            sys.stdout.buffer.write(value.encode("utf-8"))
            return 0
        if args.snapshot_stdin:
            incoming = sys.stdin.buffer.read(MAX_SOURCE+1)
            goal = decode_goal_snapshot(incoming)
            plan,_ = run(source,args.parser,goal=goal,entry=args.entry,fuel=args.fuel)
            sys.stdout.buffer.write(plan_wire(plan).encode("ascii"))
            return 0
        goal = Goal(args.goal_kind,args.goal_assumptions,args.goal_text) if args.plan else None
        value, ty = run(source, args.parser, goal=goal, entry=args.entry, fuel=args.fuel)
        print(plan_wire(value) if args.plan else show_value(value) + " : " + ty, end="" if args.plan else "\n")
        return 0
    except (Error, OSError, ValueError, RecursionError) as exc:
        print(f"ChickenML: {exc}", file=sys.stderr); return 1


if __name__ == "__main__":
    sys.exit(main())
