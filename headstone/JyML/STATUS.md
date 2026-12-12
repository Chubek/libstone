# JyML implementation status

## Stage 1 — Language contract and frontend: Gate passed

- `docs/grammar.ebnf`, `docs/language.md`, `README.md`: documented the
  source grammar, precedence, module layout, evaluation order, locations,
  embedded lexer modes and AST output.
- `src/Lexer.am8`, `src/Parser.am8`: implemented the located frontend in
  Amalgam8, including nested ML comments and interpolation. `src/host.cpp`
  supplies byte input, storage, and JSON transport.
- `scripts/jymlc.py`, `Makefile`: added `--emit-tokens`, `--emit-ast`, located
  frontend diagnostics and the cumulative `check-1` target. The original CLI
  still lowers the executable subset through the checked SDK.
- `tests/check_frontend.py`, `tests/frontend.jyml`, `tests/frontend.tokens`,
  `tests/frontend.ast`, `tests/surface.jyml`: added deterministic snapshots,
  positive and malformed inputs, atomic-output checks, and a Node execution
  fixture. The original `tests/check.sh` still exercises the bootstrap.

Verification:

| Command or run | Result |
|---|---|
| `make clean && make check` before changes | Bootstrap passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Clean, warning-free build; bootstrap and Stage 1 gate passed. The bootstrap AMIR replay matched and Node ran both execution fixtures. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 37 tests passed before and after the changes. |
| Run `build/jymlc` by absolute path from `/tmp/opencode` | `--check`, both JSON modes and JS compilation succeeded; Node verified `answer === 42n` and `ready === true`. |
| Native parser built with UBSan; 500 seeded byte and token-like inputs in each output mode | No sanitizer failures; each run emitted valid JSON or a diagnostic with no partial output. |

No known Gate 1 failures. At this gate, richer syntax was parsed only. Node,
CSS and XPath literals captured raw text and located JyML holes; their
inner grammars and runtime semantics are later-stage work.

## Stage 2 — Typed functional core: Gate passed

- `src/Infer.am8`: lexical resolution, annotations, Hindley–Milner inference
  with occurs checking and the value restriction, and recursive binding groups.
- `src/Lower.am8`, `runtime/core.mjs`: declaration-site specialization,
  currying, closure capture, recursion, and primitive operations lowered to
  the checked `functional-v1` profile.
- `src/Compiler.am8`, `src/Storage.am8`, `src/host.cpp`, `scripts/jymlc.py`,
  `scripts/generate.cpp`, `Makefile`: integrated the passes with
  `--infer`, `--emit-typed-ir`, existing output modes and `check-2`. The build
  uses the Amalgam8 embedding API with a larger, finite expansion work budget.
- `cornerstone/Amalgam8/SDK`: added backward-compatible public export aliases
  to the functional profile, with SDK documentation and regressions. JyML
  uses the generic feature to retain Unicode and apostrophes in export names.
- `tests/core.jyml`, `tests/check_core.py`, `tests/check_frontend.py`,
  `README.md`, `docs/language.md`: added cumulative execution, inference,
  and rejection checks, and documented the monomorphic export rule.

| Command or run | Result |
|---|---|
| `make check-1` and `make clean && make check` before changes | Last recorded gate and bootstrap passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Warning-free build; Gates 1 and 2 passed. Node executed captured closures, polymorphic applications, recursion, partial application, negative division, skipped traps, and all primitive representations. SDK replay matched the generated JS. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 39 tests passed, including the two new export-alias tests. |
| Invoke `build/jymlc` from `/tmp/opencode` | `--check`, `--infer`, `--emit-typed-ir`, `--emit-amir` and JS output succeeded; Node verified selected values including a Unicode export. |
| Native compiler built with UBSan; Stage 2 fixture in typed-IR and AMIR modes | Both modes produced valid JSON without a sanitizer diagnostic. |

No known Gate 2 failures. Large mutually recursive groups can exceed the
specialization work budget because peers expand into nested recursive closures.
Primitive runtime imports use absolute file URLs into the checkout;
relocatable output is Stage 4 work.

## Stage 3 — Data, effects and modules: Gate passed

- `src/Infer.am8`, `src/InferCoverage.am8`, `src/InferLiteral.am8`: added
  aggregate and nominal data types, references and mutation, value restriction
  for mutable values, typed externals, and matrix-based match checking.
- `src/Lower.am8`, `runtime/core.mjs`: lower construction, field access,
  mutation, guarded patterns and collection operations through typed imports
  in checked `functional-v1`. Wide literals use bounded-depth construction.
- `src/Linker.am8`, `src/Compiler.am8`, `src/Parser.am8`, `src/Storage.am8`,
  `src/host.cpp`, `scripts/jymlc.py`, `scripts/generate.cpp`: added canonical
  source imports, source-aware diagnostics, module and signature resolution,
  foreign module binding, and located compound types in typed IR.
- `tests/data/`, `tests/check_data.py`, `Makefile`, `README.md`,
  `docs/language.md`: added the cumulative data gate and documented the
  module, signature, collection and mutation semantics.

| Command or run | Result |
|---|---|
| `make check-2` and `make clean && make check` before changes | Last recorded gate and bootstrap passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Warning-free build; Gates 1–3 passed. Node executed multi-file tree traversal, collection folds, projection, matches, typed externals, and shared mutable state. SDK replay matched the generated JS. |
| Gate 3 effect assertions | The scrutinee and applicable failed guard performed exactly two effects; an inapplicable guard did not run. A later pattern saw the failed guard's array mutation, and application evaluated in order `123`. |
| Gate 3 diagnostics and width regression | Cycles, mutable polymorphism, duplicate constructors, unknown fields, incomplete/redundant cases and signature mismatches were rejected. A 600-element list and a 600-element array compiled and ran. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 39 tests passed. |
| Invoke `build/jymlc` from `/tmp/opencode` | `--check`, `--infer`, typed IR, AMIR and JavaScript output succeeded for the multi-file fixture. Node verified traversal, projection, mutation order and the foreign call. |
| UBSan build; multi-file fixture and 150 seeded Boolean-tuple pattern matrices | No sanitizer diagnostics. Coverage and redundancy agreed with exhaustive enumeration. |

No known Gate 3 failures. Abstract signature types require a nominal
variant implementation; structural aliases can be declared with manifest
equations. Coverage diagnostics report missing constructors where possible
and identify redundant cases; they do not generate complete nested witnesses.
