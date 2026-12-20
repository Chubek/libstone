"""One host-side AST lowering strategy for two distinct object languages."""
from pathlib import Path
from typus_embed import Language, Session, Spec, Term

HERE = Path(__file__).resolve().parent


def clike(node):
    tag, *args = node
    if tag == "int":
        return Term.call("Integer", Term.literal(args[0]))
    if tag == "bool":
        return Term.call("Boolean", Term.literal(args[0]))
    if tag == "var":
        return Term.call("Var", Term.literal(args[0]))
    return Term.call({"add": "Add", "address": "Address", "deref": "Deref"}[tag],
                     *(clike(arg) for arg in args))


def mllike(node):
    tag, *args = node
    if tag == "int":
        return Term.call("Lit", Term.literal(args[0]))
    if tag == "var":
        return Term.call("Var", Term.literal(args[0]))
    if tag == "lambda":
        name, typ, body = args
        return Term.call("Lam", Term.literal(name), Term.name(typ), mllike(body))
    if tag == "let":
        name, value, body = args
        return Term.call("Let", Term.literal(name), mllike(value), mllike(body))
    return Term.call({"apply": "App", "pair": "Pair"}[tag],
                     *(mllike(arg) for arg in args))


def main():
    c = Language(Session.from_file(HERE / "Clike.typ"), clike)
    ctx = Term.call("extend", "Empty", Term.literal("x"), "CInt")
    print("C-like:", c.infer(("address", ("var", "x")), context=ctx).type)
    ml = Language(Session.from_file(HERE / "MLlike.typ"), mllike)
    ast = ("let", "id", ("lambda", "x", "TInt", ("var", "x")),
           ("apply", ("var", "id"), ("int", 42)))
    print("ML-like:", ml.infer(ast).type)
    # A proof assistant can use the native dependent kernel instead of HasType.
    proof = (Spec("Proof")
             .theorem("identity", "forall P : Prop. P -> P",
                      "lambda P : Prop => lambda p : P => p")
             .compile())
    print("Proof:", proof.infer("identity"))
    assert proof.verify("identity", "forall P : Prop. P -> P")


if __name__ == "__main__":
    main()
