"""Generator-time LLSynth and CCLog bridge for canonical ArchML IRGen.

CCLog lowering is intentionally a bounded closed-expression subset. It does
not certify HOL-to-machine correspondence. Every emitted mathematical
intermediate must fit its chosen 64-bit representation before code emission.
"""
from __future__ import annotations

import ast
import hashlib
import json
from pathlib import Path
import re

from archml import database
from archml.compiler import compile_file
from archml.diagnostics import ArchMLError
from .core import generate_ir, get_representation, write_generated_directory

MAX_INPUT = 4 * 1024 * 1024
MAX_TOKENS = 20000
MAX_DEPTH = 64
MAX_OPS = 20000
ID = re.compile(r"[A-Za-z][A-Za-z_0-9]{0,63}\Z")
INT = re.compile(r"(?:0|-?[1-9][0-9]*)\Z")
SCALARS = {"Int", "Nat", "Bool"}
TYPE = {"Int": ("IR_TYPE_SINT", 64), "Nat": ("IR_TYPE_UINT", 64), "Bool": ("IR_TYPE_BOOL", 1)}


def fail(message):
    raise ArchMLError("LLSynth/CCLog: " + message)


def _read(path):
    with Path(path).open("rb") as stream:
        raw = stream.read(MAX_INPUT + 1)
    if len(raw) > MAX_INPUT:
        fail("input byte limit")
    return raw


def _digest(raw):
    return hashlib.sha256(raw).hexdigest()


def generate_artifacts(representation, sources=(), *, stages=False, features=None):
    """Return actual IRGen artifacts and source dependency digests.

    ArchDBs are accepted explicitly, or .arch sources with all relative
    imports; no architecture is required for a target-independent IR.
    """
    sources = tuple(sources)
    deps = {}
    dbs = []
    for name in sources:
        path = Path(name).resolve(strict=True)
        if path.suffix == ".arch":
            dbs.append(compile_file(path, features=features, dependencies=deps))
        else:
            if features is not None:
                fail("feature overrides require an ArchML source")
            raw = _read(path)
            deps[str(path)] = _digest(raw)
            dbs.append(database.loads(raw.decode("utf-8"), source=str(path)))
    if features is not None and not sources:
        fail("feature overrides need an architecture")
    files = generate_ir(representation, dbs, run_stages=stages)
    # Generator source changes must invalidate LLSynth's dependency manifest.
    import archml
    import archbe
    for package in (archml, archbe):
        root = Path(package.__file__).resolve().parent
        for path in sorted(root.rglob("*")):
            if path.is_file() and "__pycache__" not in path.parts and path.suffix in {".py", ".c", ".h", ".sh", ".json"}:
                deps[str(path)] = _digest(_read(path))
    return {"representation": get_representation(representation).NAME,
            "architectures": [d["architecture"] for d in dbs],
            "files": files, "dependencies": dict(sorted(deps.items()))}


def read_tokens(text):
    """Read the flat string vector printed by a Python LLSynth interpreter.

    JSON arrays also work. Validate size, type and individual lexemes before
    joining; never execute Python or treat a supplied string as source code.
    """
    if len(text.encode("utf-8")) > MAX_INPUT:
        fail("token stream byte limit")
    try:
        try:
            tokens = json.loads(text)
        except json.JSONDecodeError:
            tokens = ast.literal_eval(text)
    except (ValueError, SyntaxError, RecursionError, MemoryError) as exc:
        fail("invalid token vector: " + str(exc))
    if type(tokens) is not list or not 1 <= len(tokens) <= MAX_TOKENS:
        fail("expected bounded nonempty token vector")
    if any(type(t) is not str or len(t) > 64 or not (t in {"(", ")", ","} or ID.fullmatch(t) or INT.fullmatch(t)) for t in tokens):
        fail("invalid token lexeme")
    return tokens


class Lower:
    """Build SSA-like temporaries using the generated typed-tac C API."""

    def __init__(self, model):
        if not isinstance(model, dict) or model.get("version") != 1:
            fail("expected CCLog semantics.json version 1")
        self.sorts = model.get("sorts")
        self.ctors = model.get("constructors")
        self.start = model.get("start")
        if type(self.sorts) is not dict or type(self.ctors) is not dict or len(self.sorts) > 128 or len(self.ctors) > 1024:
            fail("invalid CCLog signature")
        if not all(type(k) is str and ID.fullmatch(k) and v in SCALARS and k not in SCALARS for k, v in self.sorts.items()):
            fail("invalid CCLog sort")
        if self.start not in self.sorts:
            fail("unknown start sort")
        for name, ctor in self.ctors.items():
            if not isinstance(name, str) or not ID.fullmatch(name) or type(ctor) is not dict or set(ctor) not in ({"result", "fields", "semantics"}, {"result", "fields", "semantics", "semantic_types"}) or ctor["result"] not in self.sorts:
                fail("invalid constructor")
            fields = ctor["fields"]
            if type(fields) is not list or len(fields) > 32:
                fail("invalid constructor fields")
            seen = set()
            for f in fields:
                if type(f) is not list or len(f) != 2 or not isinstance(f[0], str) or not ID.fullmatch(f[0]) or f[0] in seen or f[1] not in self.sorts.keys() | SCALARS:
                    fail("invalid constructor field")
                seen.add(f[0])
        self.lines = []
        self.tokens = []
        self.pos = 0

    def kind(self, sort):
        return sort if sort in SCALARS else self.sorts[sort]

    def temp(self, kind, value, expression):
        lo, hi = {"Int": (-(1 << 63), (1 << 63)-1), "Nat": (0, (1 << 64)-1), "Bool": (0, 1)}[kind]
        if not lo <= value <= hi:
            fail(f"{kind} intermediate is out of fixed-width range")
        if len(self.lines) >= MAX_OPS:
            fail("lowering operation limit")
        n = len(self.lines)
        self.lines.append(f"    IR_Temp t{n} = {expression};\n    if (t{n} == IR_TEMP_NONE) goto bad;")
        return kind, value, f"t{n}"

    @staticmethod
    def ctype(kind):
        k, width = TYPE[kind]
        return f"ir_type({k}, {width}, 0)"

    def constant(self, kind, value):
        bits = value & ((1 << 64)-1)
        return self.temp(kind, value, f"ir_build_constant(&p, b, {self.ctype(kind)}, UINT64_C({bits}))")

    def binary(self, op, x, y):
        k, a, lhs = x
        z, b, rhs = y
        if k != z:
            fail("mixed denotation types")
        if op in {"add", "sub", "mul"} and k in {"Int", "Nat"}:
            value = {"add": lambda: a+b, "sub": lambda: a-b, "mul": lambda: a*b}[op]()
            result = k
        elif op in {"eq", "lt"} and (op == "eq" or k != "Bool"):
            value = int(a == b if op == "eq" else a < b)
            result = "Bool"
        elif op in {"and", "or", "xor"} and k == "Bool":
            value = int({"and": a & b, "or": a | b, "xor": a ^ b}[op])
            result = "Bool"
        else:
            fail("unsupported typed denotation operation " + op)
        return self.temp(result, value, f"ir_build_binary(&p, b, IR_OP_{op.upper()}, {self.ctype(result)}, {lhs}, {rhs})")

    def term(self, node, env, expected, depth=0, types=None):
        if depth > MAX_DEPTH or type(node) is not list or not node or type(node[0]) is not str:
            fail("malformed or overdeep denotation")
        op, *args = node
        children = [None] * len(args)
        if types is not None:
            if type(types) is not list or len(types) != 2 or types[0] not in SCALARS or type(types[1]) is not list:
                fail("malformed denotation type tree")
            if expected is not None and expected != types[0]:
                fail("inconsistent denotation type tree")
            expected = types[0]
            count = 0 if op in {"var", "number", "bool"} else len(args)
            if len(types[1]) != count:
                fail("denotation type tree arity mismatch")
            if count:
                children = types[1]
        if op == "var" and len(args) == 1 and isinstance(args[0], str) and args[0] in env:
            value = env[args[0]]
        elif op == "number" and len(args) == 1 and isinstance(args[0], str) and len(args[0]) <= 21 and INT.fullmatch(args[0]):
            if expected not in {"Int", "Nat"}:
                fail("ambiguous numeric denotation type")
            value = self.constant(expected, int(args[0]))
        elif op == "bool" and len(args) == 1 and type(args[0]) is bool:
            value = self.constant("Bool", int(args[0]))
        elif op in {"add", "sub", "mul", "and", "or", "eq", "lt", "le", "imp"} and len(args) == 2:
            operand = "Bool" if op in {"and","or","imp"} else expected if op in {"add","sub","mul"} else self.infer(args[0], env, depth+1) or self.infer(args[1], env, depth+1)
            if types is not None and op in {"eq","lt","le"}:
                operand = children[0][0]
            if operand is None:
                fail("cannot infer comparison operand type from CCLog's untyped numeric literal")
            if op == "sub" and operand == "Nat":
                fail("natural subtraction is unsupported")
            x, y = (self.term(a, env, operand, depth+1, t) for a, t in zip(args, children))
            if op == "le":
                value = self.binary("xor", self.binary("lt", y, x), self.constant("Bool", 1))
            elif op == "imp":
                value = self.binary("or", self.binary("xor", x, self.constant("Bool", 1)), y)
            else:
                value = self.binary(op, x, y)
        elif op in {"not","neg","succ"} and len(args) == 1:
            kind = {"not":"Bool", "neg":"Int", "succ":"Nat"}[op]
            x = self.term(args[0], env, kind, depth+1, children[0])
            value = self.binary({"not":"xor","neg":"sub","succ":"add"}[op],
                                self.constant(kind, 0), x) if op=="neg" else self.binary("xor" if op=="not" else "add", x, self.constant(kind, 1))
        else:
            fail("unsupported or malformed denotation " + op)
        if expected is not None and value[0] != expected:
            fail("denotation result type mismatch")
        return value

    def infer(self, node, env, depth):
        if depth > MAX_DEPTH or type(node) is not list or not node:
            fail("malformed denotation")
        op = node[0]
        if op == "var" and len(node) == 2 and isinstance(node[1], str) and node[1] in env:
            return env[node[1]][0]
        if op in {"bool","and","or","not","eq","lt","le","imp"}:
            return "Bool"
        if op == "neg":
            return "Int"
        if op == "succ":
            return "Nat"
        if op in {"add","sub","mul"} and len(node) == 3:
            return self.infer(node[1], env, depth+1) or self.infer(node[2], env, depth+1)
        return None

    def take(self, expected=None):
        if self.pos >= len(self.tokens):
            fail("unexpected end of constructor token vector")
        t = self.tokens[self.pos]
        self.pos += 1
        if expected is not None and t != expected:
            fail("expected " + expected)
        return t

    def parse(self, sort, depth=0):
        if depth > MAX_DEPTH:
            fail("constructor depth limit")
        token = self.take()
        if sort in SCALARS:
            if sort == "Bool":
                if token not in {"true","false"}:
                    fail("boolean literal expected")
                return self.constant(sort, int(token == "true"))
            if not INT.fullmatch(token) or len(token) > 20:
                fail("invalid fixed-width integer literal")
            return self.constant(sort, int(token))
        ctor = self.ctors.get(token)
        if ctor is None or ctor["result"] != sort:
            fail("constructor sort mismatch")
        self.take("(")
        env = {}
        for i, (name, field_sort) in enumerate(ctor["fields"]):
            if i:
                self.take(",")
            env[name] = self.parse(field_sort, depth+1)
        self.take(")")
        return self.term(ctor["semantics"], env, self.kind(sort), types=ctor.get("semantic_types"))

    def lower(self, tokens):
        self.tokens = tokens
        result = self.parse(self.start)
        if self.pos != len(tokens):
            fail("trailing constructor token")
        return result


def lower_cclog(model, tokens, sources=(), *, stages=False, dependencies=None):
    """Lower checked closed constructor syntax to generated C99 typed TAC.

    Uses the real builder and verifier in IR.c; the caller builds and runs
    BuildProgram.c to materialize Program.i. The model describes exact HOL
    denotations, but this consumer handles only range-checked closed inputs.
    """
    if type(tokens) is not list or not tokens or len(tokens) > MAX_TOKENS or any(type(t) is not str or len(t) > 64 for t in tokens):
        fail("invalid token vector")
    lower = Lower(model)
    kind, value, result = lower.lower(tokens)
    bundle = generate_artifacts("typed-tac", sources, stages=stages)
    if dependencies is not None:
        dependencies.update(bundle["dependencies"])
    files = bundle["files"]
    body = "\n".join(lower.lines)
    files["BuildProgram.c"] = f'''/* Generated by the CCLog/ArchML bridge; range-checked closed expression. */
#include "IR.h"
#include <stdio.h>
int main(void) {{
    IR_Program p; IR_Diagnostic d;
    ir_program_init(&p);
    IR_Block b = ir_add_block(&p, "entry");
    if (b == IR_BLOCK_NONE) goto bad;
{body}
    if (!ir_build_return(&p, b, {result}, IR_TEMP_NONE)) goto bad;
    if (!ir_verify(&p, &d)) {{ fprintf(stderr, "%s\\n", d.message); goto bad; }}
    if (!ir_print_program_i(&p, stdout)) goto bad;
    ir_program_destroy(&p); return 0;
bad:
    ir_program_destroy(&p); return 1;
}}
'''
    files["CCLogLowering.json"] = json.dumps({
        "version": 1, "type": kind, "value": str(value), "operations": len(lower.lines),
        "assurance": "closed-range-checked-typed-tac; generated IR verifier required; no HOL correspondence certificate"
    }, sort_keys=True, indent=2) + "\n"
    return files
