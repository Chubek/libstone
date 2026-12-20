# Opt-in SMT obligations

`typus_smt.py` is an independent Python 3 API for checking explicit
refinement-style obligations. The low-level API does not automatically connect
to Typus; an explicit adapter described below uses the Typus parser and checker.
Neither API changes kernel refinement introduction or creates a theorem or
Typus proof term. The separate `typed-ir` CLI can optionally use an SMT backend
for a refinement check; see [TYPED-IR.md](TYPED-IR.md).

```python
from typus_smt import Sort, var, lit, app, verify, HeadstoneBackend

x = var("self", Sort.INT)
lo = app("<=", lit(1), x)
hi = app("<=", x, lit(12))
result = verify([lo, hi], app(">", x, lit(0)),
                HeadstoneBackend("/path/to/libsmtlib2_c.so"))
print(result.status.value, result.detail)
```

Alternatively use `CommandBackend(["z3", "-in", "-smt2"], timeout=10)` or
another trusted SMT-LIB command. It is executed without a shell. Headstone's
shared C ABI can be built as documented in
`headstone/SMTLIB2/bindings/python/README.md`. The Headstone backend loads
the Headstone Python binding and a separately built shared object; it does
not compile one automatically. `make install` includes the Python binding.

Construct Bool/Int variables using `var(name, Sort.BOOL)` or `Sort.INT`, and
literal values using `lit`. `app` accepts binary `and`, `or`, `implies`, `+`,
`-`, `=`, `!=`, `<`, `<=`, `>`, `>=`, and unary `not`. Variables are safely
renamed in the emitted script. `obligation_script(assumptions, goal)` exposes
the generated SMT-LIB 2 query for inspection; it asserts the assumptions and
the negated goal in logic `ALL`.

## Typus refinement adapter

The extensionless executable can be loaded as a Python module. Supply a
checked, loaded kernel and explicit local context:

```python
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
from typus_smt import verify_typus_refinement, HeadstoneBackend

loader = SourceFileLoader("typus_kernel", "./typus")
typus = module_from_spec(spec_from_loader(loader.name, loader))
loader.exec_module(typus)
kernel = typus.Kernel()
kernel.load("examples/Types.typ")
result = verify_typus_refinement(
    typus, kernel, "x", "Month", {"x": "Int"},
    HeadstoneBackend("/path/to/libsmtlib2_c.so"),
    assumptions=["x >= 1", "x <= 12"])
```

The adapter parses and type-checks the target, value, and assumptions against
the supplied kernel, expands the target alias, and substitutes actual arguments
and `self` into the declared refinement predicate. Context locals must be
unshadowed, explicitly declared `Int` or `Bool`; base and parameter types
must be exactly those types. Unsupported expression forms and global
constants in predicates are rejected rather than approximated. Top-level
conjunctions in the resulting goal are checked as separate obligations; a
counterexample to any one refutes the conjunction. This improves coverage of
Headstone's bounded arithmetic fragment. The caller is responsible for
ensuring the supplied assumptions actually hold in the Typus context. The
adapter does not infer context invariants or authorize a kernel type judgment.

`verify` returns `Result`: `PROVED` means the selected solver returned `unsat`
for that query; `COUNTEREXAMPLE` means it returned `sat` (no model is returned);
`UNKNOWN` and `ERROR` are distinct and never prove anything. These are trusted
solver results, not independently checked certificates. Inconsistent
assumptions prove every goal, so callers must ensure assumptions are appropriate.
Headstone handles only documented bounded fragments and may return unknown or
an error for valid queries. Other solvers may have different coverage and
semantics. No quantifiers, arithmetic multiplication, division, floats,
datatypes, symbolic Typus definitions, dependent types or automatic AST
translation are provided. Do not equate SMT integers with machine integers or
assume this API verifies arbitrary Typus types.

Run the standalone tests with `python3 -m unittest discover -s tests -p
'test_typus_smt.py' -v` from `moonstone/typus`. Set `SMTLIB2_C_LIB` to test an
already-built Headstone library; otherwise the Headstone integration test is
skipped.
