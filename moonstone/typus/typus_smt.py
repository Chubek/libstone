"""Explicit, opt-in SMT obligations for Typus refinements.

This module does not modify Typus's checker or turn solver answers into kernel
proof terms. See SMT.md for the trust boundary and supported expression subset.
"""
from dataclasses import dataclass
from enum import Enum
import importlib.util
from pathlib import Path
import re
import subprocess


class Sort(Enum):
    BOOL = "Bool"
    INT = "Int"


@dataclass(frozen=True)
class Expr:
    sort: Sort
    op: str
    args: tuple = ()


def var(name, sort):
    if not isinstance(name, str) or not name:
        raise ValueError("variable name must be a nonempty string")
    if not isinstance(sort, Sort):
        raise ValueError("unsupported sort")
    return Expr(sort, "var", (name,))


def lit(value):
    if type(value) is bool:
        return Expr(Sort.BOOL, "lit", (value,))
    if type(value) is int:
        return Expr(Sort.INT, "lit", (value,))
    raise ValueError("only Bool and Int literals are supported")


def app(op, *args):
    """Construct a sort-checked expression from the supported operator set."""
    signatures = {
        "not": ((Sort.BOOL,), Sort.BOOL), "and": ((Sort.BOOL, Sort.BOOL), Sort.BOOL),
        "or": ((Sort.BOOL, Sort.BOOL), Sort.BOOL), "implies": ((Sort.BOOL, Sort.BOOL), Sort.BOOL),
        "+": ((Sort.INT, Sort.INT), Sort.INT), "-": ((Sort.INT, Sort.INT), Sort.INT),
        "<": ((Sort.INT, Sort.INT), Sort.BOOL), "<=": ((Sort.INT, Sort.INT), Sort.BOOL),
        ">": ((Sort.INT, Sort.INT), Sort.BOOL), ">=": ((Sort.INT, Sort.INT), Sort.BOOL),
    }
    if op in ("=", "!="):
        if len(args) != 2 or not all(isinstance(a, Expr) for a in args) or args[0].sort != args[1].sort:
            raise ValueError("equality requires two expressions of the same sort")
        return Expr(Sort.BOOL, op, args)
    if op not in signatures:
        raise ValueError("unsupported operator: " + str(op))
    inputs, result = signatures[op]
    if len(args) != len(inputs) or any(not isinstance(a, Expr) or a.sort != s for a, s in zip(args, inputs)):
        raise ValueError("incorrect argument sorts for " + op)
    return Expr(result, op, args)


def _validate(expr, variables):
    # Expr is public, so validate even manually constructed trees.
    if not isinstance(expr, Expr) or not isinstance(expr.args, tuple):
        raise ValueError("invalid expression")
    if expr.op == "var":
        if len(expr.args) != 1 or var(expr.args[0], expr.sort) != expr:
            raise ValueError("invalid variable")
        name = expr.args[0]
        if name in variables and variables[name] != expr.sort:
            raise ValueError("variable used with different sorts: " + name)
        variables[name] = expr.sort
    elif expr.op == "lit":
        if len(expr.args) != 1 or lit(expr.args[0]) != expr:
            raise ValueError("invalid literal")
    else:
        for arg in expr.args:
            _validate(arg, variables)
        if app(expr.op, *expr.args) != expr:
            raise ValueError("invalid expression sort")


def obligation_script(assumptions, goal):
    """Encode assumptions => goal as a satisfiability query for its negation."""
    assumptions = tuple(assumptions)
    variables = {}
    for expr in (*assumptions, goal):
        _validate(expr, variables)
        if expr.sort != Sort.BOOL:
            raise ValueError("assumptions and goal must be Bool")
    names = {name: "v" + str(i) for i, name in enumerate(sorted(variables))}

    def render(e):
        if e.op == "var":
            return names[e.args[0]]
        if e.op == "lit":
            v = e.args[0]
            if type(v) is bool:
                return "true" if v else "false"
            return str(v) if v >= 0 else "(- %d)" % -v
        args = " ".join(render(a) for a in e.args)
        if e.op == "!=":
            return "(not (= %s))" % args
        return "(%s %s)" % ("=>" if e.op == "implies" else e.op, args)

    # ALL supports both Boolean and linear integer expressions in Headstone.
    lines = ["(set-logic ALL)"]
    lines.extend("(declare-const %s %s)" % (names[n], variables[n].value) for n in sorted(variables))
    lines.extend("(assert %s)" % render(e) for e in assumptions)
    lines.extend(["(assert (not %s))" % render(goal), "(check-sat)"])
    return "\n".join(lines) + "\n"


class Status(Enum):
    PROVED = "proved"
    COUNTEREXAMPLE = "counterexample"
    UNKNOWN = "unknown"
    ERROR = "error"


@dataclass(frozen=True)
class Result:
    status: Status
    detail: str = ""


def _answer(output):
    # An unexpected response must never be treated as evidence.
    response = output.strip()
    return {"unsat": Result(Status.PROVED), "sat": Result(Status.COUNTEREXAMPLE),
            "unknown": Result(Status.UNKNOWN)}.get(response, Result(Status.ERROR, response or "empty solver response"))


class CommandBackend:
    """A selected SMT-LIB subprocess, passed as an argument vector, not a shell."""
    def __init__(self, argv, timeout=10):
        if not argv or isinstance(argv, (str, bytes)) or timeout <= 0:
            raise ValueError("provide a nonempty argument vector and positive timeout")
        self.argv = tuple(argv)
        self.timeout = timeout

    def check(self, script):
        try:
            p = subprocess.run(self.argv, input=script, text=True, capture_output=True, timeout=self.timeout)
        except (OSError, subprocess.TimeoutExpired) as exc:
            return Result(Status.ERROR, str(exc))
        if p.returncode:
            return Result(Status.ERROR, p.stderr.strip() or "solver exited with status %d" % p.returncode)
        return _answer(p.stdout)


class HeadstoneBackend:
    """Headstone SMTLIB2's optional shared C ABI; each query gets a new session."""
    def __init__(self, library_path):
        here = Path(__file__).resolve().parent
        binding = here.parent / "share/typus/smtlib2.py"
        if not binding.is_file():
            binding = here.parent / "smtlib2.py"
        if not binding.is_file():
            binding = here.parent.parent / "headstone/SMTLIB2/bindings/python/smtlib2.py"
        spec = importlib.util.spec_from_file_location("_typus_headstone_smtlib2", binding)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        self.module = module
        self.library = module.Library(str(library_path))

    def check(self, script):
        try:
            with self.library.new_session() as session:
                if session.execute(script) != self.module.SMTLIB2_STATUS_OK:
                    return Result(Status.ERROR, session.last_error() or "Headstone execution failed")
                return _answer(session.responses())
        except (ValueError, OSError, self.module.SMTLIB2Error) as exc:
            return Result(Status.ERROR, str(exc))


def verify(assumptions, goal, backend):
    """Check an explicit obligation; PROVED is conditional on the selected solver."""
    return backend.check(obligation_script(assumptions, goal))


def verify_typus_refinement(typus, kernel, term, expected, context, backend, assumptions=()):
    """Check one Typus refinement introduction without changing the kernel.

    term, expected and assumptions are Typus source strings. context maps local
    names to the literal Typus types 'Int' or 'Bool'. The caller supplies the
    imported Typus module and its already-loaded Kernel instance.
    """
    context = dict(context)
    if kernel.pts is not None:
        raise ValueError("PTS mode is not supported")
    for name, ty in context.items():
        if (not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_]\w*", name)
                or name == "_" or name in kernel.types or name in kernel.defs
                or typus.level(name) is not None or ty not in ("Int", "Bool")):
            raise ValueError("context must contain unshadowed Int/Bool locals")

    t = kernel.parse(term)
    target = kernel.parse(expected)
    kernel.sort(target, context)
    target = kernel.norm(target)
    head, args = typus.split(target)
    if not isinstance(head, str) or head not in kernel.refines:
        raise ValueError("expected type is not a refinement")
    params, base, pred = kernel.refines[head]
    if len(args) != len(params) or any(name == "self" for name, _ in params):
        raise ValueError("unsupported refinement parameters")
    substitutions = {}
    for (name, ty), arg in zip(params, args):
        ty = typus.sub(ty, substitutions)
        if ty not in ("Int", "Bool"):
            raise ValueError("only Int/Bool refinement parameters are supported")
        kernel.check(arg, ty, context)
        substitutions[name] = arg
    base = typus.sub(base, substitutions)
    if base not in ("Int", "Bool"):
        raise ValueError("only Int/Bool refinement bases are supported")
    kernel.check(t, base, context)
    goal = typus.sub(pred, {**substitutions, "self": t})
    kernel.check(goal, "Bool", context)
    parsed_assumptions = [kernel.parse(a) for a in assumptions]
    for a in parsed_assumptions:
        kernel.check(a, "Bool", context)

    def translate(node):
        if isinstance(node, str):
            if node in context:
                return var(node, Sort.INT if context[node] == "Int" else Sort.BOOL)
            if node in ("True", "False"):
                return lit(node == "True")
            if re.fullmatch(r"-?[0-9]+", node):
                return lit(int(node))
            raise ValueError("unsupported Typus atom: " + node)
        if isinstance(node, tuple) and len(node) == 3:
            op = {"==": "=", "!=": "!=", "and": "and", "or": "or",
                  "+": "+", "-": "-", "<": "<", "<=": "<=", ">": ">", ">=": ">="}.get(node[0])
            if op is not None:
                return app(op, translate(node[1]), translate(node[2]))
        raise ValueError("unsupported Typus expression")

    # Also check the translated sorts, independently of Typus's subtype edges.
    translated_term = translate(t)
    if translated_term.sort != (Sort.INT if base == "Int" else Sort.BOOL):
        raise ValueError("term does not have the refinement's SMT base sort")
    for (_, ty), arg in zip(params, args):
        if translate(arg).sort != (Sort.INT if ty == "Int" else Sort.BOOL):
            raise ValueError("refinement parameter sort mismatch")
    def conjuncts(node):
        if isinstance(node, tuple) and len(node) == 3 and node[0] == "and":
            yield from conjuncts(node[1])
            yield from conjuncts(node[2])
        else:
            yield node

    translated_assumptions = [translate(a) for a in parsed_assumptions]
    # Translate everything before running a query, so unsupported syntax cannot
    # produce a partial success. Each failed conjunct witnesses a failed whole.
    goals = [translate(part) for part in conjuncts(goal)]
    pending = None
    for part in goals:
        result = verify(translated_assumptions, part, backend)
        if result.status == Status.COUNTEREXAMPLE:
            return result
        if result.status != Status.PROVED and (pending is None or result.status == Status.ERROR):
            pending = result
    return pending or Result(Status.PROVED)
