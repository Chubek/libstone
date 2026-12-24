"""Educational implicational natural-deduction checker, not full HOL.

Formulas contain atoms and implications. Proof terms have an assumption index,
an implication introduction binder, or modus ponens. The proof checker
synthesizes a type for the term under a tuple context; an exported checked
claim must have an empty context and its type must equal the requested one.
This is an executable specification sketch, not a production trust boundary.
"""
from dataclasses import dataclass

class Rejected(ValueError):
    """Malformed proof, wrong conclusion, or resource bound reached."""

@dataclass(frozen=True)
class Atom:
    name: str

@dataclass(frozen=True)
class Imp:
    premise: "Formula"
    conclusion: "Formula"

Formula = Atom | Imp

@dataclass(frozen=True)
class Hyp:
    index: int  # nearest binder = 0

@dataclass(frozen=True)
class Intro:
    premise: Formula
    body: "Proof"

@dataclass(frozen=True)
class Apply:
    function: "Proof"
    argument: "Proof"

Proof = Hyp | Intro | Apply

@dataclass(frozen=True)
class Limits:
    nodes: int = 10000
    depth: int = 96

class _Meter:
    def __init__(self, limits: Limits):
        if type(limits) is not Limits or type(limits.nodes) is not int or type(limits.depth) is not int:
            raise Rejected("invalid limits")
        if not (1 <= limits.nodes <= 100000 and 1 <= limits.depth <= 96):
            raise Rejected("limits out of educational checker bounds")
        self.remaining = limits.nodes
        self.depth = limits.depth

    def tick(self, depth: int):
        self.remaining -= 1
        if self.remaining < 0 or depth > self.depth:
            raise Rejected("resource bound reached")


def _formula(f: Formula, m: _Meter, depth: int):
    m.tick(depth)
    if type(f) is Atom:
        if type(f.name) is not str or not (1 <= len(f.name) <= 128) or not f.name.isidentifier():
            raise Rejected("invalid atom name")
    elif type(f) is Imp:
        _formula(f.premise, m, depth + 1)
        _formula(f.conclusion, m, depth + 1)
    else:
        raise Rejected("invalid formula")


def _same(a: Formula, b: Formula, m: _Meter, depth: int) -> bool:
    m.tick(depth)
    if type(a) is Atom and type(b) is Atom:
        return a.name == b.name
    if type(a) is Imp and type(b) is Imp:
        return _same(a.premise, b.premise, m, depth+1) and _same(a.conclusion, b.conclusion, m, depth+1)
    return False


def _infer(p: Proof, ctx: tuple[Formula, ...], m: _Meter, depth: int) -> Formula:
    m.tick(depth)
    if type(p) is Hyp:
        if type(p.index) is not int or not (0 <= p.index < len(ctx)):
            raise Rejected("assumption out of scope")
        return ctx[-1 - p.index]
    if type(p) is Intro:
        _formula(p.premise, m, 0)
        return Imp(p.premise, _infer(p.body, ctx + (p.premise,), m, depth+1))
    if type(p) is Apply:
        fn = _infer(p.function, ctx, m, depth+1)
        arg = _infer(p.argument, ctx, m, depth+1)
        if type(fn) is not Imp or not _same(fn.premise, arg, m, 0):
            raise Rejected("modus ponens premise mismatch")
        return fn.conclusion
    raise Rejected("unknown proof node")


def check(claim: Formula, proof: Proof, limits: Limits = Limits()) -> Formula:
    """Check a closed claim; return the inferred matching formula or reject.

    The return value is not an opaque production theorem token. Use check()
    to validate a proof every time, rather than trusting a caller's formula.
    """
    m = _Meter(limits)
    _formula(claim, m, 0)
    inferred = _infer(proof, (), m, 0)
    _formula(inferred, m, 0)
    if not _same(claim, inferred, m, 0):
        raise Rejected("proved formula differs from requested claim")
    return inferred


if __name__ == "__main__":
    P, Q, R = map(Atom, ("P", "Q", "R"))
    identity = Intro(P, Hyp(0))
    composition = Intro(Imp(P, Q), Intro(Imp(Q, R),
                    Intro(P, Apply(Hyp(1), Apply(Hyp(2), Hyp(0))))))
    print("identity:", check(Imp(P, P), identity))
    print("composition:", check(Imp(Imp(P,Q), Imp(Imp(Q,R), Imp(P,R))), composition))
    try:
        check(Imp(P, Q), identity)
    except Rejected as exc:
        print("false claim rejected:", exc)
    else:
        raise RuntimeError("expected rejection")
