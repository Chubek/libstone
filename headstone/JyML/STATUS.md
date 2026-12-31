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

At Stage 4, direct saturated self-tail calls were stack-safe when the curried
prefix only bound parameters. See Stage 8 for expanded tail-call handling.
Local foreign JavaScript files must accompany the generated module in the same
relative layout.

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

## Stage 7 — Events, async and browser applications: Gate passed

- `scripts/generate_events.py`, `src/Markup.am8`, `src/Parser.am8`,
  `src/Infer.am8`, `src/Linker.am8`, `src/Lower.am8`, `src/host.cpp`: add
  the generated event catalog and typed event, listener, control, and Promise
  operations. The checker validates handler types and event targets.
- `runtime/core.mjs`: manage listeners by native node identity, reactivate
  retained listeners once on remount, and invalidate disposed nodes and their
  aliases. Add native control operations and Promise fulfillment, mapping,
  recovery, observation, and JavaScript interop.
- `scripts/jymlc.py`, `examples/{counter,form,search}.jyml`: emit standalone
  HTML and provide three applications written using the shipped prelude.
- `tests/check_apps.py`, `tests/events/`, `tests/offline_browser.mjs`,
  `Makefile`, `README.md`, and `docs/`: add the cumulative browser gate and
  document the event and Promise APIs.

| Command or run | Result |
|---|---|
| `make check-6` and a clean cumulative build before changes | Last recorded gate and bootstrap passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Warning-free build; Gates 1–7 passed from clean sources. |
| `make -j2 check-7` | Gates 1–7 passed. Firefox checked listener removal, remounting without duplicate callbacks, invalidated aliases, typed control and canvas operations, native Promise fulfillment and rejection, and nested Promise payloads. Both optimization modes replayed byte-for-byte through the SDK. |
| Offline Firefox gate | Opened counter, form, search, and escaping fixtures as `file:` pages with HTTP(S) blocked. Verified button clicks, native keyboard typing, filtering, submit cancellation, and async success and failure. |
| Gate 7 diagnostics | Rejected raw handlers, incompatible handlers and targets, wrong element operations, incompatible Promise recovery types, and external modules in `--html` output without replacing a prior file. |
| Invoke `build/jymlc` from `/tmp/opencode` | Inferred the search app's event types, emitted optimized standalone HTML for an entry module importing the counter, and verified the result offline in Firefox. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 43 tests passed. |

Standalone HTML embeds compiler-generated modules and the JyML runtime.
Programs importing foreign JavaScript can use ES module output.

## Stage 8 — JyML 1.0 verification: Gate passed

- `scripts/jymlc.py`, `scripts/repl.mjs`, `scripts/package.py`, and `Makefile`:
  add CLI help and version, persistent REPL evaluation, install/uninstall,
  reproducible source and runtime archives, and isolated release verification.
- `examples/release/` and `tests/check_release_app.py`: build and exercise a
  multi-module trail finder in both browser engines. The app combines
  recursive variants, polymorphic code, typed dynamic attributes, CSS, XPath,
  DOM events, and Promise fulfillment and rejection.
- `src/`, `runtime/core.mjs`, and the Amalgam8 SDK: fix stack growth for
  curried-pattern tail calls and passed-through lexical continuations,
  incorrect signature checks on phantom parameters, import I/O failures,
  DOM replacement failures that moved nodes, Promise rejection coercion,
  and CSS/markup validation.
- `src/Linker.am8`, `src/Infer.am8`, and `src/Lower.am8`: check constrained
  modules against their implementation types and expose fresh abstract
  identities. Lower projected values using their checked representations.
- `addons/`, `docs/reference.md`, `docs/migration.md`, and `docs/release.md`:
  provide editor syntax packs, a prelude/CLI reference, migration guidance,
  pinned offline test tools, and the feature-to-test matrix.

| Command or run | Result |
|---|---|
| `make check-7` before changes | Last recorded gate passed. |
| `make -j2 check` | The cumulative suite, Stage 8 compiler regressions, CLI and installation tests, and the offline release app passed. |
| `make check-release`: clean source-bundle build and runnable tests | Gates 1–7, the multi-module app, CLI and REPL, installation, and targeted regressions passed. Stages 4–8 ran browser cases in both Firefox and Chromium. |
| SDK and tool checks | All 44 SDK tests passed. Neovim detected and highlighted JyML; bat built and used the shipped syntax. Missing Chromium failed preflight. |
| Repeat builds and installation | Normalized IR, AST, JavaScript and HTML, generated catalogs, and both archives matched byte for byte. The installed and archive compilers ran from `/tmp/opencode`; uninstall preserved unrelated files. |
| Debug audit | UBSan reported no errors on 500 seeded malformed sources. Regression tests cover curried-pattern tail calls and trap ordering, phantom signature parameters, malformed imports, DOM replacement, Promise handling, and attribute validation. `higher-order-tail.jyml` now returns `100000n` with and without `-O2`. |
| Final language assertions in `make check-release` | [`opaque-alias.jyml`](tests/release/opaque-alias.jyml) compiles and returns `42n`. [`opaque-escape.jyml`](tests/release/opaque-escape.jyml) is rejected at the attempt to use the implementation type. The higher-order tail assertion passes. |
| Module signature regressions | Node verified parameterized seals, higher-order representations, nested signatures, and projected recursive variants in default and `-O2` builds. The REPL checked opacity and recovered after a rejected phrase from `/tmp/opencode`. |

## Platform extension — Standard libraries, WebAssembly, WebGPU and Jyfile

- Filled all 26 existing stdlib package directories with typed source and
  Jyfile manifests. Added installed, canonical `std:Name` source resolution,
  embedding for shipped host modules, and documentation in docs/platform.md.
- Added real native WebAssembly validation, import-free instantiation,
  single-scalar numeric call wrappers, memory snapshots/growth and explicit
  lifetime. Added native WebGPU device acquisition, f32 storage-buffer compute,
  basic canvas drawing, error propagation, and resource disposal.
- Added `jybuild` for JSON Jyfile module, HTML and test targets, local source
  linking, parallel builds, safe output paths, check/run/test/list/clean,
  installation and source/runtime distribution.
- Added `check-platform`, `check-webgpu`, platform runtime and install
  assertions, and the executable examples/platform project.

| Command/run | Observed result |
|---|---|
| Before changes: `make clean && make -j2 check` | Compiler built; Gates 1–3 passed; Gate 4 blocked by missing Firefox. |
| Amalgam8 SDK unittest discovery | All 44 tests passed. |
| After changes: `JYML_BROWSERS=chromium make -j2 check-8` | Gates 1–3 passed; Gate 4 failed to start Chromium (launcher exists, executable is missing). |
| `make check-platform` | Passed: all 26 packages checked, optimized/unoptimized execution, native WASM add returned 42, memory/error checks, standard-library values/errors, standalone output, Jyfile validation, simulated GPU compute/render lifecycle. |
| `python3 tests/check_cli.py` | Passed. |
| `python3 tests/check_install.py` | Passed after disabling bytecode generation in the project driver: relocated installed stdlib imports and project driver, uninstall. |
| `python3 tests/check_regressions.py` | Browser portion blocked by missing Firefox. |
| `python3 tests/check_webgpu.py` | JyML WebGPU fixture compiled; real browser launch blocked by missing Firefox. Native GPU execution not verified in this environment. |

This increment is a host-runtime integration rather than a WASM/WGSL
compiler backend. See the platform reference for exclusions (including
WASI, imported WASM capabilities, full TOML/YAML, generic channels, advanced
render resources, and remote package resolution). Tests do not claim GPU
hardware conformance or a fully passing cumulative release gate.

## Portable standard libraries

Added 30 packages under stdlib/ with Jyfile manifests, 15 in JyML and
15 using typed bindings to runtime/portable.mjs. scripts/jymlc.py embeds
the new runtime. See docs/stdlib.md and the check-stdlib Makefile target.

- Pre-change make clean && make check passed stages 1–3 and stopped at
  the stage 4 browser gate because Firefox was unavailable.
- The Amalgam8 SDK unittest suite passed all 44 tests.
- make check-stdlib check-platform passed. The new tests execute normal
  and -O2 builds in Node, check type errors and inspect bundled HTML.
- Repeating tests/check_stdlib.py with JYML_TEST_COMPILER pointing to
  the staged install passed, as did python3 tests/check_install.py.
- Browser execution of these new libraries remains unverified.

## Expanded standard library and typed JavaScript hatch

- Expanded 28 existing packages and added 13 new packages (71 total):
  Bitwise, BytesExt, Checksum, Deque, Graph, Heap, IntArray, Math,
  OrderedMap, Regex, Sort, UUID and Validation.
- Extended portable algorithms and host-runtime operations in
  runtime/portable.mjs and runtime/stdlib.mjs; preserved existing imports
  and Jyfile conventions. See docs/stdlib.md for the supported APIs and
  format subsets.
- Implemented `js { ... }` in Lexer.am8, Parser.am8, Infer.am8,
  Lower.am8, Linker.am8 and scripts/jymlc.py. Hatches use typed curried
  operands, effectful evaluation, static imports and primitive/function
  boundary checks. See docs/javascript-hatch.md and examples/hatch.jyml.
- Added tests/check_hatch.py and expanded tests/check_stdlib.py and
  tests/portable_runtime.mjs; integrated check-hatch into the Makefile.

| Command/run | Observed result |
|---|---|
| Baseline `make clean && make check` | Gates 1–3 passed; Gate 4 blocked by missing Firefox. |
| Amalgam8 SDK unittest discovery | 44 tests passed. |
| `make -j2 check-3` | Passed after changes. |
| `make check-hatch check-stdlib` | Passed: normal and optimized Node execution, hatch type/syntax negative tests, 46 package cases and portable runtime edge cases. |
| `make check-platform` | Passed: all 71 packages type-checked and platform assertions passed. |
| `python3 tests/check_install.py` | Passed. |

Real-browser execution remains unverified. TOML and YAML support documented
subsets, not complete specifications. JavaScript hatches are trusted host
code, not a sandbox; their delimiter scanner does not implement full
ECMAScript regular-expression lexical-goal disambiguation, and internal
JavaScript stack frames are not mapped back to JyML offsets.
