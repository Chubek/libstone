# Amalgam8 SDK

The Amalgam8 SDK turns Amalgam8 into an **adapter between languages**. The core
compiler lowers the staged S-expression DSL into a single C11 header or C++ CLI.
The SDK keeps that core intact and adds a portable intermediate representation
plus declarative descriptions, so the *same* program can be emitted as source in
several very different languages and computing paradigms.

Three artifacts drive it:

| Artifact | Location | Role |
| --- | --- | --- |
| **AMIR** | `.amir.json` | A portable JSON IR that mirrors the core `Unit` 1:1 — the lingua franca. |
| **Target descriptions** | `targets/*.t` | Declarative syntax tables: how each AMIR node kind is spelled in one target language. |
| **Paradigm interfaces** | `targets/ti/*.ti` | Describe a computing paradigm (imperative, functional, dataflow, categorical, combinatory) a target subscribes to. |

Pipeline:

```text
.am8 (subset) --parse_am8--> AMIR --adapt(target, paradigm)--> source
                                              |
            C / C++ / Python / Java / SML / OCaml / Crystal
```

**Honest scope.** The SDK is a *syntax adapter*, not a re-implementation of the
compiler. Its bundled `.am8` front-end (`parse_am8`) accepts a documented
**subset** of the DSL; staging, macros, imports and native forms are handled only
by the full-fidelity C++ core. Functional and control-flow constructs are lowered
by each target's templates (a template-approximated mapping), not evaluated,
type-checked or optimized by the engine. See [AMIR](docs/AMIR.md) and
[ARCHITECTURE](docs/ARCHITECTURE.md).

## Additive, no build step

The SDK does **not** touch the core compiler (`Amalgam8Base.hpp`, `Emitter.hpp`
and friends). AMIR mirrors the C++ `Unit`/`Decl`/`Stmt`/`Expr`/`Type` structs, so a
future `--emit-amir` switch on the core compiler would be a mechanical
serialization — no change to `targets/` or `SDK/` is required. The SDK itself is a
standalone, dependency-free **Python 3.8+** package (standard library only;
`jsonschema` is optional). There is no C++ toolchain and no CMake target.

## Install and use

No installation or build step is required. Put the SDK directory on `PYTHONPATH`
(or `cd` into it) and run the module:

```sh
# from the repository root
export PYTHONPATH="$PWD/cornerstone/Amalgam8/SDK"
python3 -m am8sdk --version

# equivalently:
cd cornerstone/Amalgam8/SDK
python3 -m am8sdk --version
```

By default the targets directory is `../targets` relative to the package. Override
it with the `AM8_TARGETS` environment variable (or the global `--targets DIR` CLI
flag):

```sh
export AM8_TARGETS=/path/to/alternative/targets
python3 -m am8sdk targets
```

## Quickstart

```sh
cd cornerstone/Amalgam8/SDK

# list the available target descriptions
python3 -m am8sdk targets

# validate every .t/.ti file and their cross-references
python3 -m am8sdk validate

# parse the .am8 subset and emit C (the verified reference target)
python3 -m am8sdk adapt --target C --from-am8 examples/minimal.am8 -o /tmp/minimal.h

# adapt an existing AMIR document to another language
python3 -m am8sdk adapt --target Python examples/minimal.amir.json
```

The `C` target is the verified reference included in this checkout; the other six
targets are supplied as independent `targets/*.t` data files.

## Python API

Every public name is importable from the top-level package (`import am8sdk`):

```python
import am8sdk as a

src = open("examples/minimal.am8", encoding="utf-8").read()
amir = a.parse_am8(src)                          # .am8 subset -> AMIR dict
t = a.load_target(a.default_targets_dir(), "C")
p = a.load_paradigm(a.default_targets_dir(), t.data["paradigm"])
print(a.adapt(amir, t, p))                       # -> C source
```

`load_amir` reads and structurally validates an AMIR document, `validate_all`
checks every target and paradigm, and `adapt_file(...)` is a one-call convenience
for the whole pipeline. See [the API reference](docs/ARCHITECTURE.md#sdk-public-api)
for the full list of names.

## Targets and paradigms

The schema defines **7 targets** — `C`, `C++`, `Python`, `Java`, `SML`, `OCaml`,
`Crystal` — and **5 paradigms** — `imperative`, `functional`, `dataflow`,
`category`, `comblogic`. Targets are pure data: JSON `.t` files validated by
[`targets/target.schema.json@v1`](../targets/target.schema.json@v1). A `.t` file
must set `id` to its file stem, `schema` to `1`, and reference a real `.ti` in its
`paradigm`/`hints`. Verify the whole set with:

```sh
python3 -m am8sdk validate
```

## Documentation

- [ARCHITECTURE.md](docs/ARCHITECTURE.md) — pipeline, modules, template renderer.
- [AMIR.md](docs/AMIR.md) — AMIR schema and the `.am8` subset front-end.
- [TARGETS.md](docs/TARGETS.md) — authoring `.t` and `.ti` files.
- [CLI.md](docs/CLI.md) — `python -m am8sdk` subcommands.
- [Docs index](docs/README.md).
- [Normative contract — `../docs/adapter.md`](../docs/adapter.md) — the source of truth for AMIR, target format, template contract, API and CLI.

## Semantic compilation to Node: the exact-int profile

This is an opt-in compiler path, not the SDK's default syntax adapter. It checks
a narrow, ML-shaped language before it passes lowered AMIR to `Node.t`:

```sh
cd cornerstone/Amalgam8/SDK
python3 -m am8sdk adapt -t Node --from-ml examples/exact-int.ml -o /tmp/exact-int.mjs
node --input-type=module -e 'import { quotient } from "file:///tmp/exact-int.mjs"; console.log(String(quotient))'
# -2
```

The MiniML subset admits sequential top-level `let name [: type] = expression`
declarations and `type name = type` aliases, with optional `;;` separators and
nested `(* ... *)` comments. Scalar types are `int` and `bool`. Expressions
include decimal integers, booleans, earlier values, parentheses, unary `+`/
`-`/`not`, arithmetic `+ - * / mod`, comparisons `= <> < <= > >=`, and
short-circuit `&& ||`. The output is an ES module whose values are named
exports. Duplicate definitions, forward references, and names reserved by
the Node target are diagnosed.

This profile uses **unbounded mathematical Int**, emitted as JavaScript
`bigint`, not C or OCaml's machine integers. Division truncates toward zero;
the remainder has the dividend's sign (or is zero). Division or remainder by
zero raises `RangeError`; short-circuiting skips unreachable traps. Bool
operands are checked instead of coerced. Resolved scalar aliases are explicitly
erased; unsupported constructs are rejected instead of quietly dropped.
Functions, closures, variants, modules/imports, mutation, FFI and machine-width
arithmetic are outside this first profile.

To supply AMIR v1 instead, run `python3 -m am8sdk adapt -t Node --semantics
exact-int input.amir.json`. This is a promise from the AMIR producer that the
program has this profile's arithmetic semantics. Only API units with ordered
exported constants and named scalar aliases are accepted. Do not select this
profile for native C/C++ AMIR where fixed-width behavior matters. There is no
mandatory AMIR schema change: the MiniML frontend adds a
`source_semantics: "exact-int"` marker; native C AMIR marked `"am8-c"` is
rejected by this path. The lowering rewrites checked integer tokens into
BigInt literals for rendering. The `Node.t` descriptor advertises this
profile through its optional `semantic_profiles` list. Plain `adapt` and `adapt --from-am8` continue to use legacy
syntax-only adaptation.

## Checked functional ES modules

External compilers can emit the [functional-v1 profile](docs/functional.md)
directly. The JavaScript target supports browser ES modules and exact-int
MiniML. The Node target also accepts functional-v1.
