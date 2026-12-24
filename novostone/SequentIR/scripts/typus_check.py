#!/usr/bin/env python3
"""Check cut/continuation typing judgments with the in-process Typus SDK."""
import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent.parent / "moonstone" / "typus"))
from typus_embed import Session, Term


def typ(name):
    if name.startswith("lin:"):
        return Term.call("Linear", typ(name[4:]))
    if name.startswith("aff:"):
        return Term.call("Affine", typ(name[4:]))
    return Term.name({"u32": "U32", "bool": "BoolT"}[name])


def check(source):
    book = Session.from_file(ROOT / "spec" / "SequentIR.typ")
    lines = [line.split() for line in source.splitlines() if line.strip()]
    signatures, joins = {}, {}
    current = None
    for t in lines:
        if t[0] == "extern":
            signatures[t[1]] = (t[6:], t[2])
        elif t[0] == "func":
            current = t[1]
            signatures[current] = (None, t[2])
        elif t[0] == "join":
            params = [x.split(":", 1)[1] for x in t[2:]]
            joins[current, t[1]] = params
            if signatures[current][0] is None:
                signatures[current] = (params, signatures[current][1])
    count = 0

    def prove(judgment, *args):
        nonlocal count
        book.derive(Term.call(judgment, *args))
        count += 1

    def compatible(actual, expected):
        prove("Compatible", typ(actual), typ(expected))

    for t in lines:
        if t[0] == "func":
            current = t[1]
        elif t[0] == "join":
            env = dict(x.split(":", 1) for x in t[2:])
        elif t[0] in ("cut", "return", "jump", "branch"):
            def operand(x):
                if x in ("true", "false"):
                    return "bool"
                if x.isdecimal():
                    return "u32"
                return env[x]

            def transfer(edge):
                dest, *args = edge
                params = joins[current, dest]
                if len(args) != len(params):
                    raise ValueError("continuation arity mismatch")
                for a, b in zip(args, params):
                    compatible(operand(a), b)

            if t[0] == "cut":
                op = t[1]
                args = [operand(a) for a in t[2:-2]]
                name, result = t[-1].split(":", 1)
                if op.startswith("call."):
                    params, ret = signatures[op[5:]]
                    if len(args) != len(params):
                        raise ValueError("call arity mismatch")
                    for a, b in zip(args, params):
                        compatible(a, b)
                    compatible(ret, result)
                else:
                    prove("Unary" if len(args) == 1 else "Primitive",
                          Term.literal(op), *(typ(a) for a in args), typ(result))
                env[name] = result
            elif t[0] == "return":
                compatible(operand(t[1]), signatures[current][1])
            elif t[0] == "jump":
                transfer(t[1:])
            else:
                compatible(operand(t[1]), "bool")
                bar = t.index("|")
                transfer(t[2:bar])
                transfer(t[bar+1:])
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file")
    parser.add_argument("--seqir", default=str(ROOT / "build" / "seqir"))
    args = parser.parse_args()
    # The native verifier also checks single-use contexts, lexical scope and
    # program well-formedness before the independent type-rule derivations.
    source = subprocess.check_output([args.seqir, "format", args.file], text=True)
    print(f"Typus verified {check(source)} typing judgments")


if __name__ == "__main__":
    main()
