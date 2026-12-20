"""Checked, versioned single-expression TypedIR for Typus.

SMT-backed refinement checks are conditional on the selected solver and are
never presented as Typus kernel proof terms.
"""
import argparse
from collections import Counter
import importlib.machinery
import json
import operator
from pathlib import Path

import typus_smt as smt


_typus = importlib.machinery.SourceFileLoader(
    "_typus_core", str(Path(__file__).with_name("typus"))
).load_module()


def _canonical(term, scope=None, depth=0, *, abstract=False):
    """Keep lexical references distinct from globals and from shadowed locals."""
    if scope is None:
        scope = {}
    if isinstance(term, str):
        return scope.get(term, term)
    if isinstance(term, (tuple, list)) and term:
        if term[0] in _typus.BIND:
            tag, name, domain, body = term
            prefix = "$dict:" if name.startswith("$dict") else "$bound:"
            local = prefix + str(depth)
            # Replay must distinguish a bound reference from a forged atom
            # whose spelling is the annotation's synthetic bound name.
            ref = depth if abstract else local
            return (tag, local, _canonical(domain, scope, depth, abstract=abstract),
                    _canonical(body, {**scope, name: ref}, depth + 1, abstract=abstract))
        return tuple(_canonical(item, scope, depth, abstract=abstract) for item in term)
    raise ValueError("invalid TypedIR term")


def _node_id(path):
    return ".".join(map(str, (0, *path)))


class _NodeTrace:
    def __init__(self, nodes, path=(), scope=None):
        self.nodes = nodes
        self.path = path
        self.scope = {} if scope is None else scope

    def child(self, index, binder_name):
        scope = self.scope
        if binder_name is not None:
            scope = {**scope, binder_name: "$local:" + _node_id(self.path)}
        return _NodeTrace(self.nodes, (*self.path, index), scope)

    def record(self, typ):
        self.nodes[self.path] = _canonical(typ, self.scope)


def _smt_expr(k, term):
    if isinstance(term, str):
        if term in ("True", "False"):
            return smt.lit(term == "True")
        try:
            return smt.lit(int(term))
        except ValueError:
            pass
        sort = k.norm(k.infer(term))
        if sort not in ("Int", "Bool"):
            raise ValueError("unsupported SMT atom: " + term)
        return smt.var(term, smt.Sort.INT if sort == "Int" else smt.Sort.BOOL)
    if not isinstance(term, tuple) or len(term) != 3:
        raise ValueError("unsupported SMT expression: " + _typus.show(term))
    op = {"==": "=", "!=": "!=", "and": "and", "or": "or",
          "+": "+", "-": "-", "<": "<", "<=": "<=", ">": ">", ">=": ">="}.get(term[0])
    if op is None:
        raise ValueError("unsupported SMT expression: " + _typus.show(term))
    return smt.app(op, _smt_expr(k, term[1]), _smt_expr(k, term[2]))


def _affine(expr):
    """Return the constant and signed variable coefficients of an Int term."""
    if expr.op == "lit":
        return expr.args[0], Counter()
    if expr.op == "var":
        return 0, Counter({expr.args[0]: 1})
    left, right = expr.args
    c, coefficients = _affine(left)
    d, other = _affine(right)
    if expr.op == "+":
        coefficients.update(other)
        return c + d, coefficients
    coefficients.subtract(other)
    return c - d, coefficients


_COMPARISONS = {"=": operator.eq, "!=": operator.ne, "<": operator.lt,
                "<=": operator.le, ">": operator.gt, ">=": operator.ge}


def _smt_proof(goal):
    """Derive a small, solver-independent proof of a translated Bool goal."""
    if goal == smt.lit(True):
        return {"rule": "true"}
    if goal.op in ("and", "or"):
        left, right = map(_smt_proof, goal.args)
        if goal.op == "and" and left is not None and right is not None:
            return {"rule": "and", "premises": [left, right]}
        if goal.op == "or" and left is not None:
            return {"rule": "or-left", "premises": [left]}
        if goal.op == "or" and right is not None:
            return {"rule": "or-right", "premises": [right]}
    if goal.op in _COMPARISONS:
        left, right = goal.args
        if left.sort == smt.Sort.INT:
            constant, coefficients = _affine(smt.app("-", left, right))
            if not any(coefficients.values()) and _COMPARISONS[goal.op](constant, 0):
                return {"rule": "constant-affine-comparison", "difference": constant}
        elif goal.op == "=" and left == right:
            return {"rule": "bool-equality-reflexive"}
    return None


def build(book, expression, expected=None, backend=None, fuel=100000):
    """Check one closed expression and return a serializable TypedIR.

    With an expected refinement and an explicit backend, the kernel checks the
    base type and the solver must prove the instantiated refinement predicate.
    No assumptions are supplied to the solver.
    """
    return _build(book, expression, expected, backend, fuel)


def _build(book, expression, expected, backend, fuel, replay_smt=False):
    k = _typus.Kernel(fuel=fuel)
    k.load(book)
    return build_kernel(k, str(Path(book).resolve()), expression, expected,
                        backend, replay_smt=replay_smt)


def build_kernel(k, source, expression, expected=None, backend=None, *, replay_smt=False):
    """Build a checked closed-expression artifact in an already loaded kernel."""
    term = k.parse(expression)
    nodes = {}
    trace = _NodeTrace(nodes)
    evidence = {"kind": "typus-kernel", "status": "checked"}
    if expected is None:
        typ = k.norm(k.infer(term, trace=trace))
        trace.record(typ)
    else:
        typ = k.parse(expected, "<expected>")
        k.sort(typ, {})
        normalized_type = k.norm(typ)
        head, args = _typus.split(normalized_type)
        if (backend is not None or replay_smt) and head in k.refines:
            params, base, predicate = k.refines[head]
            if len(args) != len(params) or any(name == "self" for name, _ in params):
                raise ValueError("unsupported refinement parameters")
            replacements = dict(zip((name for name, _ in params), args))
            base = k.norm(_typus.sub(base, replacements))
            if base not in ("Int", "Bool"):
                raise ValueError("SMT refinements require an Int or Bool base")
            k.check(term, base, {}, trace=trace)
            goal = k.norm(_typus.sub(predicate, {**replacements, "self": term}))
            k.check(goal, "Bool", {})
            translated = _smt_expr(k, goal)
            if not replay_smt:
                result = smt.verify([], translated, backend)
                if result.status != smt.Status.PROVED:
                    raise ValueError("SMT refinement not proved: " + result.status.value +
                                     (": " + result.detail if result.detail else ""))
            evidence = {"kind": "smt", "status": "proved",
                        "trust": "solver", "goal": goal,
                        "base_check": "typus-kernel"}
            if backend is not None:
                evidence["backend"] = type(backend).__name__
            proof = _smt_proof(translated)
            if proof is not None:
                evidence["certificate"] = {"kind": "bool-affine-v1", "proof": proof}
        else:
            k.check(term, typ, {}, trace=trace)
        typ = normalized_type
    evidence["replay"] = {"expression": expression, "expected": expected}
    return {"schema": "typus.typed-ir", "version": 1,
             "module": k.module, "source": str(source),
             "expression": term, "type": typ, "evidence": evidence,
             "nodes": [{"id": _node_id(path), "type": nodes[path]} for path in sorted(nodes)]}


def replay(book, artifact, fuel=100000):
    """Recheck a TypedIR judgment and its annotations against a supplied book.

    A solver-free SMT replay requires a supported certificate, which is checked
    against the actual instantiated predicate. Raises on rejection.
    """
    return replay_with(artifact, lambda expression, expected, is_smt:
                       _build(book, expression, expected, None, fuel, replay_smt=is_smt))


def replay_with(artifact, rebuild):
    """Validate an artifact with a trusted function that rechecks its inputs."""
    try:
        evidence = artifact["evidence"]
        inputs = evidence["replay"]
        expression, expected = inputs["expression"], inputs["expected"]
        kind = evidence["kind"]
        if not isinstance(expression, str) or expected is not None and not isinstance(expected, str):
            raise ValueError("invalid TypedIR replay inputs")
        if kind not in ("typus-kernel", "smt"):
            raise ValueError("unknown TypedIR evidence kind")
        if kind == "smt" and "certificate" not in evidence:
            raise ValueError("solver-trusted result has no replayable certificate")
        rebuilt = rebuild(expression, expected, kind == "smt")
        rebuilt_evidence = rebuilt["evidence"]
        if kind == "smt":
            if ("certificate" not in rebuilt_evidence
                    or _canonical(evidence["goal"], abstract=True)
                    != _canonical(rebuilt_evidence["goal"], abstract=True)):
                raise ValueError("SMT evidence does not establish the instantiated predicate")
            evidence = {key: value for key, value in evidence.items() if key not in ("backend", "goal")}
            rebuilt_evidence = {key: value for key, value in rebuilt_evidence.items() if key != "goal"}
        # Compare JSON encodings for the evidence and nodes so both raw Python
        # and JSON-round-tripped artifacts work, and Bool and Int stay distinct.
        if (any(artifact[key] != rebuilt[key] for key in ("schema", "module"))
                or type(artifact["version"]) is not int or artifact["version"] != rebuilt["version"]
                or any(_canonical(artifact[key], abstract=True) != _canonical(rebuilt[key], abstract=True)
                       for key in ("expression", "type"))
                or json.dumps(artifact["nodes"], sort_keys=True) != json.dumps(rebuilt["nodes"], sort_keys=True)
                or json.dumps(evidence, sort_keys=True) != json.dumps(rebuilt_evidence, sort_keys=True)):
            raise ValueError("TypedIR does not match replayed judgment")
    except (AttributeError, KeyError, TypeError) as exc:
        raise ValueError("invalid TypedIR artifact") from exc
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("book")
    parser.add_argument("expression")
    parser.add_argument("--expected")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--solver", nargs="+", help="SMT-LIB command and arguments")
    group.add_argument("--headstone", help="path to Headstone SMTLIB2 shared library")
    args = parser.parse_args()
    backend = smt.CommandBackend(args.solver) if args.solver else (
        smt.HeadstoneBackend(args.headstone) if args.headstone else None)
    try:
        print(json.dumps(build(args.book, args.expression, args.expected, backend), indent=2))
    except (_typus.Error, ValueError, OSError, RecursionError) as exc:
        parser.exit(1, "typed-ir: " + str(exc) + "\n")


if __name__ == "__main__":
    main()
