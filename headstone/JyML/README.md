# JyML

An ML-to-ECMAScript compiler under development. Read [AGENTS.md](AGENTS.md)
for the eight-stage implementation contract. Start from the libstone checkout
with a C++20 compiler, POSIX shell, make, Python 3.9+, Node with ES modules,
and Firefox for the headless browser gate.

```sh
cd headstone/JyML
make check
build/jymlc --emit-tokens examples/answer.jyml
build/jymlc --emit-ast examples/answer.jyml
build/jymlc --infer examples/answer.jyml
build/jymlc --emit-typed-ir examples/answer.jyml
build/jymlc --check examples/answer.jyml
build/jymlc --emit-anf examples/answer.jyml
build/jymlc --emit-amir examples/answer.jyml
build/jymlc --emit-js-ast examples/answer.jyml
build/jymlc -O2 examples/answer.jyml -o build/answer.mjs
node --input-type=module -e 'import {answer} from "./build/answer.mjs"; console.log(answer)'
```

Stage 1 defines the [language grammar](docs/grammar.ebnf) and
[frontend contract](docs/language.md). Use `--emit-tokens` to inspect lexical
structure or `--emit-ast` for parsed syntax, including forms whose semantics
are scheduled for later stages. Both modes emit deterministic JSON.

Stage 2 executes the [typed functional core](docs/language.md#typed-functional-core):
functions, closures, recursion, local bindings, conditionals, and primitive
values. Type inference supports let-polymorphism with the value restriction.
JavaScript output exports monomorphic bindings; polymorphic bindings can be used
within JyML and are specialized at each concrete type. The example prints `42n`.

Stage 3 adds [data, effects, and modules](docs/language.md#data-effects-and-modules):
aggregate types, pattern checking, shared mutable state, source imports, and
typed ECMAScript externals.

Stage 4 emits [relocatable ES modules](docs/language.md#ecmascript-output)
with an embedded core runtime and inline source maps. Local foreign modules
keep relative imports and travel with the generated module. `-O2` enables
constant folding and removal of unused pure local bindings.

Stage 5 adds [HTML descriptions and live DOM instances](docs/language.md#html-and-dom-literals).
Markup is parsed and type-checked by JyML; interpolation can insert text,
descriptions, lists, and options. `DOM.create` and `DOM.instantiate` build
fresh browser nodes from immutable descriptions.

Stage 6 adds [typed CSS selectors and XPath](docs/language.md#css-selectors-and-xpath).
Use `DOM.select`, `DOM.selectAll`, and `DOM.evaluate` to run a checked query
against a live browser context.

Amalgam8 builds the lexer, parser, linker, type checker, and specialization
passes from `src/Compiler.am8`. `src/host.cpp` provides source I/O, storage, and
JSON transport.
`scripts/jymlc.py` passes `functional-v1` output to the checked SDK. With no
`-o` the CLI writes to stdout. Generated project files live in `build/`.
`make check-6` runs the cumulative frontend and execution gates in Node and
Firefox. Set `JYML_FIREFOX` to select a Firefox executable. See
[STATUS.md](STATUS.md) for verification details.
