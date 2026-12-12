# JyML

An ML-to-ECMAScript compiler under development. Read [AGENTS.md](AGENTS.md)
for the eight-stage implementation contract. Start from the libstone checkout
with a C++20 compiler, POSIX shell, make, Python 3.9+ and Node with ES modules.

```sh
cd headstone/JyML
make check
build/jymlc --emit-tokens examples/answer.jyml
build/jymlc --emit-ast examples/answer.jyml
build/jymlc --check examples/answer.jyml
build/jymlc --emit-amir examples/answer.jyml
build/jymlc examples/answer.jyml -o build/answer.mjs
node --input-type=module -e 'import {answer} from "./build/answer.mjs"; console.log(answer)'
```

Stage 1 defines the [language grammar](docs/grammar.ebnf) and
[frontend contract](docs/language.md). Use `--emit-tokens` to inspect lexical
structure or `--emit-ast` for parsed syntax, including forms whose semantics
are scheduled for later stages. Both modes emit deterministic JSON.

The executable subset accepts ordered top-level `let` bindings with optional
double semicolons, earlier names, booleans, canonical unsigned decimal integers,
parentheses and `+ - * /`. It exports every binding and returns BigInt results;
integer division truncates toward zero. The example prints `42n`.

Amalgam8 compiles `src/Parser.am8` and its lexer into a header. `src/host.cpp`
provides byte input, storage, and JSON transport. `scripts/jymlc.py` adapts the
bootstrap subset into checked `functional-v1` units via the SDK. With no `-o`
the CLI writes to stdout. Generated project files live in `build/`, and the
launcher depends on the checkout. `make check-1` runs the cumulative stage 1
gate; see [STATUS.md](STATUS.md) for verification details.
