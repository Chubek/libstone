# Typus 0.1.0

Typus checks books of type declarations, evaluates terms and derives judgments from rules.
The executable is also the Python source. It uses only the standard library. Python 3.10+
is recommended. The optional native smoke tests use a C++17 compiler and OCaml.

## Run

From this directory, run the following commands.

```sh
make check
make test
./typus normalize examples/Peano.typ 'Add(2,3)'
./typus infer examples/STLC.typ 'Apply(Lambda("x",TInt,Var("x")),Integer(2))'
./typus derive examples/STLC.typ 'Plus(Integer(1),Integer(2))'
./typus verify examples/Peano.typ 'sample' 'Vec(Int,1)'
./typus normalize examples/Types.typ 'Sum(Cons(Int,3,Cons(Int,5,Nil(Int))))'
```

The arithmetic queries print 5 and 8. The lambda application has type TInt.
The derivation is a JSON proof tree. An invalid expression exits with a nonzero status.

If an extractor dropped the executable bit, use `chmod +x typus` or `python3 typus`.
For a local installation run `make install PREFIX="$HOME/.local"`.
Run `./typus --help` or `./typus infer --help` for options.

## First book

Save the following as Demo.typ beside the examples directory.

```text
module Demo
variant Option(A : Type) { None Some(A) }
record Entry(A : Type) { key : String value : Option(A) }
def answer : Entry(Int) = MkEntry(Int,"answer",Some(Int,42))
theorem id(P : Prop) : P -> P = lambda p : P => p
```

Run `./typus check Demo.typ`, then `./typus normalize Demo.typ 'Entry_value(Int,answer)'`.
The result is `Some(Int, 42)`. Change 42 to True. The checker will reject the entry.

## Example books

| Book | Main features |
| --- | --- |
| examples/Peano.typ | Natural numbers, recursive functions, indexed vectors, equality, proofs and dependent pairs |
| examples/Logic.typ | Propositions, conjunction, contexts and inherited assumptions |
| examples/Types.typ | Datatypes, classes, refinements, variance and pattern matching |
| examples/Effects.typ | Effect rows, qualifiers and linear usage |
| examples/STLC.typ | Object language, variable lookup, typing rules and native checker generation |
| examples/Eval.typ | Relational evaluation with arithmetic conditions |
| examples/Cube.typ | Four Pure Type System specifications |

Read [LANGUAGE.md](LANGUAGE.md) for the actual syntax, semantics, trust assumptions and limitations.
This is experimental software. Do not rely on it as a formally verified proof kernel or as a memory safety checker.

## Integrations

`typus typed-ir` emits a checked single-expression TypedIR; `typus typemap`
emits a synthesis-oriented declaration map. See [TYPED-IR.md](TYPED-IR.md),
[TYPEMAP.md](TYPEMAP.md), and [SMT.md](SMT.md) for formats and trust boundaries.
The Python client is in [sdk/](sdk/README.md), and Lua declaration builders
are in [lua/](lua/README.md). Run `make test-integration` for the integration
tests. The optional [XBind bridge](bindings/README.md) exposes the CLI to
generated language bindings.

## Persistent embedding SDK (API v1)

For integration into a language implementation, use [EMBEDDING.md](EMBEDDING.md).
The new `typus_embed.Session` uses the real kernel in process, accepts inline
books or files, supports incremental checked declarations, and exposes both
the dependent core and user-defined object-language judgments. The Python
SDK provides term/spec builders and a host-AST `Language` adapter. The optional
`embed/` C11 shared library embeds CPython rather than launching subprocesses,
and includes a C++17 RAII wrapper. The legacy CLI/SDK remain supported.
