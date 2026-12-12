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
Stage 2 used absolute runtime imports; Stage 4 replaces them with an embedded
runtime.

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

## Stage 4 — ECMAScript backend and runtime: Gate passed

- `src/Normalize.am8`, `src/Compiler.am8`, `src/host.cpp`: normalize lowered
  functional IR and optionally fold constants and remove dead pure bindings
  with `-O2`.
- `src/Lower.am8`, `src/host.cpp`, `cornerstone/Amalgam8/SDK`: preserve source
  spans, emit a checked JavaScript AST and inline source map, and lower direct
  self-tail calls to loops. Guarded matches keep subsequent cases in tail
  position.
- `scripts/jymlc.py`, `src/Infer.am8`, `src/Linker.am8`: add `--emit-anf` and
  `--emit-js-ast`, embed the core runtime, rebase local foreign imports, and
  reject conflicting declarations of a foreign export.
- `tests/backend/`, `tests/check_backend.py`, `Makefile`, `README.md`,
  `docs/language.md`: add and document the cumulative Node and Firefox gate.

| Command or run | Result |
|---|---|
| `make check-3` and `make clean && make -j2 check` before changes | Last recorded gate and clean build passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Warning-free build; Gates 1–4 passed. |
| Gate 4 with Node and headless Firefox | Ran relocated multi-file modules in both optimization modes, with no JyML sources present at runtime. Checked 100,000-step self recursion, closure captures, reserved export names, single initialization, argument effects, and equivalent traps. |
| Gate 4 inspection, replay, and diagnostics | Repeated output was deterministic, AMIR replay matched the JavaScript byte for byte, and Node mapped a division trap to `support.jyml:7:30`. Incompatible primitive and aggregate foreign signatures were rejected without replacing the existing output. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 43 tests passed. |
| Stage 2 and 3 execution and diagnostic fixtures with `-O2` | Both suites passed, including SDK replay and the wide literal regression. |
| Invoke `build/jymlc -O2` from `/tmp/opencode` | Checking, ANF, JavaScript AST, AMIR, and JavaScript emission passed. Node verified the resulting module and located the trap at the same source column. |

Direct saturated self-tail calls are stack-safe when the curried prefix only
binds parameters. Calls with checks between arguments and calls to recursive
peers use the JavaScript stack. Local foreign JavaScript files must accompany
the generated module in the same relative layout.

## Stage 5 — Node literals and DOM construction: Gate passed

- `src/Markup.am8`, `src/Parser.am8`, `src/Storage.am8`, `src/host.cpp`,
  `scripts/generate_entities.py`: parse located markup trees and decode the
  generated HTML5 named-entity catalog and numeric references. CSS and XPath
  remain in their existing raw lexer modes.
- `src/Infer.am8`, `src/Linker.am8`, `src/Lower.am8`: add markup and live DOM
  types, check interpolation and known nesting, and lower descriptions through
  checked imports. Static, nontrapping descriptions use module-level bindings.
- `runtime/core.mjs`: create fresh native trees from immutable descriptions,
  validate dynamic attributes and nesting, and mount, replace, and remove
  instances with any number of roots.
- `tests/dom/`, `tests/check_dom.py`, `tests/browser.py`, `Makefile`,
  `README.md`, and `docs/`: add the cumulative DOM gate, updated AST snapshot,
  and usage documentation.

| Command or run | Result |
|---|---|
| `make check-4` and `make clean && make -j2 check` before changes | Last recorded gate and clean build passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Warning-free build; Gates 1–5 passed from clean sources. |
| `make -j2 check-5` | Gates 1–5 passed. Firefox checked fresh trees, text and entity decoding, list/option/template fragments, spreads, effect order, and mount/replace/remove. Node verified module evaluation without a document. Both optimization modes replayed byte-for-byte through the SDK. |
| Gate 5 diagnostics | Rejected mismatches, bad nesting (including tag-typed holes), unsafe attributes and URLs, unknown entities, bad child types, and unsafe spreads with original locations. |
| Entity and width checks | All 2,125 semicolon-terminated HTML5 names decoded to the standard-library reference values. A description with 600 interpolated siblings compiled with `-O2` and ran in order. |
| Invoke `build/jymlc` from `/tmp/opencode` | Checking, inference, optimized AMIR, and optimized JavaScript emission passed. Node loaded the result and verified immutability and effect order. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 43 tests passed. |

Markup supports a checked subset of HTML. The parser does not perform browser
error recovery. Ordinary interpolation inserts typed text and descriptions,
and does not accept raw markup or scriptable attribute contexts.

## Stage 6 — Typed CSS selectors and XPath: Gate passed

- `src/Css.am8`, `src/XPath.am8`, `src/Lexer.am8`, `src/Parser.am8`: add
  located query grammars, retain verbatim query text, infer query categories,
  and reject unsupported interpolation and syntax.
- `src/Infer.am8`, `src/Linker.am8`, `src/Lower.am8`, `src/host.cpp`,
  `runtime/core.mjs`: add `Selector`, `XPath`, and `Attribute` types and
  the native query operations. Selection preserves node identity and order;
  XPath uses the context's own document and namespace bindings.
- `tests/query/`, `tests/check_queries.py`, `tests/frontend.ast`, `Makefile`,
  `README.md`, and `docs/`: add the cumulative Firefox differential gate,
  update the AST snapshot, and document the supported query syntax.

| Command or run | Result |
|---|---|
| `make check-5` and a clean cumulative build before changes | Last recorded gate and bootstrap passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Warning-free build; Gates 1–6 passed from clean sources. |
| `make -j2 check-6` | Gates 1–6 passed. Optimized and unoptimized queries replayed byte-for-byte through the SDK. Firefox matched `querySelectorAll` and `document.evaluate` for scoped selectors, escaped names, selector lists, empty results, reverse axes, attributes, XML namespaces, and scalar values. |
| Gate 6 diagnostics | Rejected malformed queries and incompatible annotations with source locations. An unresolved XPath prefix failed at runtime. |
| Additional Firefox syntax comparison | 39 accepted and rejected CSS/XPath examples agreed with the native APIs. |
| Invoke `build/jymlc` from `/tmp/opencode` | Checking, typed IR, optimized AMIR, and optimized JavaScript emission passed. Node loaded the query descriptions without a browser document. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 43 tests passed. |

Query literals support the browser-oriented subsets described in
[`docs/language.md`](docs/language.md#css-selectors-and-xpath). CSS
pseudo-elements and namespaces, and the XPath namespace axis, variables,
and extension functions, are outside those subsets.
