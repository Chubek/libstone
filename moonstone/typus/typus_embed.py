"""Persistent Typus embedding and frontend SDK (API version 1).

The caller owns syntax lowering, semantics of the object language and trusted
specifications. All kernel operations run in process, not through the CLI.
"""
from dataclasses import dataclass
from contextlib import contextmanager
import json
from pathlib import Path
import math
import re
from threading import RLock

import typed_ir
from typus_typemap import make_typemap

_core = typed_ir._typus
API_VERSION = 1


class TypusError(Exception):
    """A rejected specification or query; the session remains usable."""


def _identifier(name):
    if (not isinstance(name, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", name)
            or name in (*_core.BIND, "forall", "requires", "_")):
        raise ValueError(f"invalid Typus identifier: {name!r}")
    return name


@dataclass(frozen=True)
class Term:
    """Composable Typus source; use explicit literal builders for host data."""
    source: str

    def __post_init__(self):
        if not isinstance(self.source, str) or not self.source.strip():
            raise ValueError("term source must be nonempty text")

    def __str__(self):
        return self.source

    @staticmethod
    def name(name):
        return Term(_identifier(name))

    @staticmethod
    def literal(value):
        if isinstance(value, bool):
            return Term("True" if value else "False")
        if isinstance(value, int):
            return Term(str(value))
        if isinstance(value, float):
            if not math.isfinite(value):
                raise ValueError("Typus literals must be finite")
            # Typus accepts decimal notation, not exponent notation.
            from decimal import Decimal
            s = format(Decimal(str(value)), "f")
            return Term(s if "." in s else s + ".0")
        if isinstance(value, str):
            return Term(json.dumps(value, ensure_ascii=True))
        raise TypeError("expected Bool, Int, Float64 or String literal")

    @staticmethod
    def call(function, *arguments):
        head = _source(function)
        return Term("(" + head + ")(" + ",".join(_source(a) for a in arguments) + ")") if arguments else Term(head)

    @staticmethod
    def binary(operator, left, right):
        if operator not in _core.OPS:
            raise ValueError("unsupported Typus binary operator")
        return Term(f"({_source(left)} {operator} {_source(right)})")

    @staticmethod
    def lambda_(name, domain, body):
        return Term(f"(lambda {_identifier(name)} : {_source(domain)} => {_source(body)})")

    @staticmethod
    def pi(name, domain, body):
        return Term(f"(forall {_identifier(name)} : {_source(domain)}. {_source(body)})")

    @staticmethod
    def sigma(name, domain, body):
        return Term(f"(sigma ({_identifier(name)} : {_source(domain)}). {_source(body)})")

    @staticmethod
    def arrow(domain, result):
        return Term(f"(({_source(domain)}) -> ({_source(result)}))")


def _source(term):
    if isinstance(term, Term):
        return term.source
    if isinstance(term, str) and term.strip():
        return term
    raise TypeError("expected Typus source text or Term")


def _positive(value, label):
    if type(value) is not int or value < 1:
        raise ValueError(f"{label} must be a positive integer")
    return value


def _json_value(value):
    # Detach kernel state and use the exact encoding of the CLI.
    return json.loads(json.dumps(value))


def _parse(k, term, path="<query>", bound=()):
    parser = _core.Parser(_source(term), path)
    if k.pts is None:
        parser.kernel = k
    tree = parser.expr(bound=tuple(bound))
    parser.finish()
    return tree


def _env(k, context):
    env = {}
    if context is not None:
        if not isinstance(context, dict):
            raise TypeError("core context must be an ordered mapping (dict)")
        for name, expr in context.items():
            _identifier(name)
            _core.need(name not in k.types and _core.level(name) is None,
                       f"shadowed or reserved local {name}")
            domain = _parse(k, expr, "<context>", env)
            k.sort(domain, env)
            env[name] = domain
    return env


def _display(tree):
    return _core.show(tree)


@dataclass(frozen=True)
class Judgment:
    goal: str
    type: str
    type_tree: object
    proof: dict


class Session:
    """An isolated, persistent checked specification environment.

    Each operation gets a fresh normalization budget. Failed loads roll back
    declarations and imports; queries do not publish declarations.
    """
    def __init__(self, *, fuel=100_000):
        self.fuel = _positive(fuel, "fuel")
        self._kernel = _core.Kernel(fuel=self.fuel)
        self._lock = RLock()
        self._sources = []

    @classmethod
    def from_source(cls, source, *, filename="<inline>", base_dir=None, fuel=100_000):
        session = cls(fuel=fuel)
        session.load_source(source, filename=filename, base_dir=base_dir)
        return session

    @classmethod
    def from_file(cls, path, *, fuel=100_000):
        session = cls(fuel=fuel)
        session.load_file(path)
        return session

    @contextmanager
    def _operation(self, theory=None):
        with self._lock:
            k = self._kernel
            try:
                if theory is not None:
                    _core.need(theory in k.theories, f"unknown theory {theory}")
                    selected = _core.Kernel(fuel=self.fuel)
                    selected.pts = k.theories[theory]
                    k = selected
                k.fuel = self.fuel
                yield k
            except (_core.Error, RecursionError, ZeroDivisionError, KeyError, OSError) as exc:
                raise TypusError(str(exc)) from exc

    def load_source(self, source, *, filename="<inline>", base_dir=None):
        with self._operation() as k:
            k.load_source(source, filename=filename, base_dir=base_dir)
            self._sources.append(str(Path(base_dir or ".") / filename))
        return self

    def load_file(self, path):
        with self._operation() as k:
            k.load(path)
            self._sources.append(str(Path(path).resolve()))
        return self

    def clear(self):
        with self._lock:
            self._kernel = _core.Kernel(fuel=self.fuel)
            self._sources.clear()

    def summary(self):
        with self._operation() as k:
            return dict(module=k.module, declarations=len(k.kinds), rules=len(k.logic),
                        theories=list(k.theories), sources=list(self._sources))

    def infer(self, expression, *, context=None, theory=None):
        """Infer the meta-language type; return its printable spelling."""
        with self._operation(theory) as k:
            env = _env(k, context)
            return _display(k.norm(k.infer(_parse(k, expression, bound=env), env)))

    def verify(self, expression, expected, *, context=None, theory=None):
        with self._operation(theory) as k:
            env = _env(k, context)
            target = _parse(k, expected, "<expected>", env)
            k.sort(target, env)
            k.check(_parse(k, expression, bound=env), target, env)
            return True

    def normalize(self, expression, *, context=None, theory=None):
        with self._operation(theory) as k:
            env = _env(k, context)
            term = _parse(k, expression, bound=env)
            k.infer(term, env)
            return _display(k.norm(term))

    def subtype(self, source, target, *, context=None, theory=None):
        with self._operation(theory) as k:
            env = _env(k, context)
            a, b = (_parse(k, x, bound=env) for x in (source, target))
            k.sort(a, env)
            k.sort(b, env)
            return k.compatible(a, b)

    def infer_object(self, expression, *, context="Empty", depth=64):
        """Derive HasType(context, expression, ?answer) for an object language."""
        with self._operation() as k:
            term = _parse(k, expression)
            _core.need(k.kinds.get(_core.split(term)[0]) != "judgment",
                       "infer_object expects an object expression, not a judgment")
            answer, proof = k.query(term, _parse(k, context), _positive(depth, "depth"))
            typ = _core.split(answer)[1][-1]
            return Judgment(_display(answer), _display(typ), _json_value(typ), proof)

    def verify_object(self, expression, expected, *, context="Empty", depth=64):
        """Check the exact requested object-language type using its rules."""
        goal = Term.call("HasType", context, expression, expected)
        return self.derive(goal, depth=depth)

    def derive(self, judgment, *, depth=64):
        """Find a proof tree for a fully specified user-defined judgment."""
        with self._operation() as k:
            term = _parse(k, judgment)
            _core.need(k.kinds.get(_core.split(term)[0]) == "judgment",
                       "derive expects a declared judgment")
            _, proof = k.query(term, depth=_positive(depth, "depth"))
            return proof

    def export(self):
        with self._operation() as k:
            return _json_value(k.export())

    def typemap(self, target=None, *, xbind_typedefs=None):
        return make_typemap(self.export(), target, xbind_typedefs=xbind_typedefs)

    def typed_ir(self, expression, expected=None, *, backend=None):
        with self._operation() as k:
            source = self._sources[-1] if self._sources else "<session>"
            return _json_value(typed_ir.build_kernel(
                k, source, _source(expression),
                None if expected is None else _source(expected), backend))

    def replay_ir(self, artifact):
        with self._operation() as k:
            return typed_ir.replay_with(artifact, lambda expression, expected, is_smt:
                typed_ir.build_kernel(k, "<session>", expression, expected,
                                      replay_smt=is_smt))

    def generate(self, backend="c++"):
        if backend not in ("c++", "ocaml"):
            raise ValueError("native backend must be c++ or ocaml")
        with self._operation() as k:
            return "\n".join(k.generate(backend)) + "\n"

    def asdl(self):
        with self._operation() as k:
            return "\n".join(k.asdl()) + "\n"

    def document(self, format="markdown"):
        if format not in ("markdown", "latex"):
            raise ValueError("document format must be markdown or latex")
        with self._operation() as k:
            return "\n".join(k.document(format)) + "\n"


class Spec:
    """Fluent builder; raw type/term fragments must be trusted Typus source."""
    def __init__(self, module="Main"):
        self._lines = ["module " + _identifier(module)]

    def declaration(self, text):
        self._lines.append(_source(text))
        return self

    def import_file(self, path):
        return self.declaration("import " + json.dumps(str(path)))

    def primitive(self, name, sort="Type"):
        return self.declaration(f"primitive {_identifier(name)} : {_source(sort)}")

    def alias(self, name, target):
        return self.declaration(f"alias {_identifier(name)} = {_source(target)}")

    def signature(self, name, type_):
        return self.declaration(f"signature {_identifier(name)} : {_source(type_)}")

    def define(self, name, type_, body):
        return self.declaration(f"def {_identifier(name)} : {_source(type_)} = {_source(body)}")

    def theorem(self, name, proposition, proof):
        return self.declaration(f"theorem {_identifier(name)} : {_source(proposition)} = {_source(proof)}")

    def record(self, name, fields, *, parameters=None):
        params = self._parameters(parameters)
        body = "; ".join(f"{_identifier(n)} : {_source(t)}" for n, t in fields.items())
        return self.declaration(f"record {_identifier(name)}{params} {{ {body} }}")

    @staticmethod
    def _parameters(parameters):
        return ("(" + ", ".join(f"{_identifier(n)} : {_source(t)}"
                               for n, t in parameters.items()) + ")") if parameters else ""

    def inductive(self, name, sort, constructors, *, parameters=None):
        params = self._parameters(parameters)
        body = "; ".join(f"{_identifier(n)} : {_source(t)}" for n, t in constructors.items())
        return self.declaration(f"inductive {_identifier(name)}{params} : {_source(sort)} {{ {body} }}")

    def refine(self, name, base, predicate, *, parameters=None):
        params = self._parameters(parameters)
        return self.declaration(f"refine {_identifier(name)}{params} = {_source(base)} where {_source(predicate)}")

    def axiom(self, name, proposition):
        return self.declaration(f"axiom {_identifier(name)} : {_source(proposition)}")

    def compute(self, name, type_, equations):
        body = "; ".join(f"{_source(pattern)} => {_source(result)}" for pattern, result in equations)
        return self.declaration(f"compute {_identifier(name)} : {_source(type_)} {{ {body} }}")

    def variant(self, name, constructors, *, parameters=None):
        forms = []
        for constructor, arguments in constructors.items():
            forms.append(_identifier(constructor) + (
                "(" + ",".join(map(_source, arguments)) + ")" if arguments else ""))
        return self.declaration(f"variant {_identifier(name)}{self._parameters(parameters)} {{ {' '.join(forms)} }}")

    def judgment(self, name, parameters):
        params = ", ".join(f"{_identifier(n)} : {_source(t)}" for n, t in parameters.items())
        return self.declaration(f"judgment {_identifier(name)}({params}) : Prop")

    def rule(self, name, conclusion, *, given=None, premises=(), requirements=()):
        """Build a rule; use declaration() for interleaved guards/premises."""
        lines = [f"rule {_identifier(name)} {{"]
        if given:
            lines.append("given " + "; ".join(f"{_identifier(n)} : {_source(t)}"
                                             for n, t in given.items()))
        if premises:
            lines.append("premise " + "; ".join(map(_source, premises)))
        if requirements:
            lines.append("require " + "; ".join(f"{_source(a)} = {_source(b)}"
                                               for a, b in requirements))
        lines.append("conclude " + _source(conclusion) + " }")
        return self.declaration("\n".join(lines))

    def source(self):
        return "\n".join(self._lines) + "\n"

    def compile(self, **options):
        return Session.from_source(self.source(), **options)


class Language:
    """Connect an existing parser/AST to a Typus environment.

    Lowering functions return Typus source or Term. The adapter does not parse
    C, ML, or any other host language and does not infer a semantics translation.
    """
    def __init__(self, session, lower_expression, *, lower_type=lambda value: value,
                 lower_context=lambda value: value, mode="object"):
        if mode not in ("core", "object"):
            raise ValueError("mode must be core or object")
        self.session = session
        self.lower_expression = lower_expression
        self.lower_type = lower_type
        self.lower_context = lower_context
        self.mode = mode

    def infer(self, node, *, context=None, depth=64):
        expression = self.lower_expression(node)
        ctx = self.lower_context(context)
        if self.mode == "object":
            return self.session.infer_object(expression, context="Empty" if ctx is None else ctx,
                                             depth=depth)
        return self.session.infer(expression, context=ctx)

    def check(self, node, expected, *, context=None, depth=64):
        expression = self.lower_expression(node)
        expected = self.lower_type(expected)
        ctx = self.lower_context(context)
        if self.mode == "object":
            return self.session.verify_object(expression, expected,
                    context="Empty" if ctx is None else ctx, depth=depth)
        return self.session.verify(expression, expected, context=ctx)


def request_json(session, request):
    """Version-1 JSON request dispatcher for foreign-language embedding."""
    message = json.loads(request)
    if not isinstance(message, dict) or type(message.get("version")) is not int or message["version"] != API_VERSION:
        raise ValueError("expected version 1 request object")
    handlers = {
        "summary": session.summary, "infer": session.infer, "verify": session.verify,
        "normalize": session.normalize, "subtype": session.subtype,
        "infer_object": session.infer_object, "verify_object": session.verify_object,
        "derive": session.derive, "export": session.export, "typemap": session.typemap,
        "typed_ir": session.typed_ir, "replay_ir": session.replay_ir,
        "generate": session.generate, "asdl": session.asdl, "document": session.document,
        "clear": session.clear,
    }
    op = message.get("op")
    args = message.get("args", {})
    if not isinstance(op, str) or op not in handlers or not isinstance(args, dict):
        raise ValueError("unknown operation or invalid args")
    if op == "typed_ir" and "backend" in args:
        raise ValueError("JSON requests cannot supply Python SMT backends")
    value = handlers[op](**args)
    if isinstance(value, Judgment):
        value = dict(goal=value.goal, type=value.type, type_tree=value.type_tree, proof=value.proof)
    return json.dumps(value, ensure_ascii=True, allow_nan=False)
