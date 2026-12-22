# Quoinstone integration ledger

This is a work-in-progress ledger, not a compatibility claim. Workers report
their changes and test evidence to the principal engineer, who alone updates
this file and integrates shared build files.

## Integration contracts

- QuoinLaTeX depends on the public `quoinstone/tex.hpp` interface, not private
  engine internals. Worker 02 owns SDK changes; consumers propose, rather than
  independently modify, shared interfaces.
- `quoinstone/math.hpp` and `postscript/math.hpp` are the existing bridge for
  semantic math. Worker 05 owns document math, worker 09 owns QuoinPS math;
  incompatible changes require principal review.
- Worker 01 owns the token machine; workers 03 and 04 must not edit it.
  Worker 07 owns layout, worker 08 owns internationalization adapters, and
  worker 06 owns math font facilities. Avoid editing another owner's files.
- Worker 12 proposes build integration; only the principal modifies shared
  Makefiles and CMake lists after reconciling changes. Workers add isolated
  tests and provide exact build commands. No worker commits or pushes.
- Unsupported behavior must fail explicitly, never return fabricated results.
  Use C++20/C11, existing facilities, bounded inputs where relevant, and
  document what was actually tested.

## Assignments

| Worker | Ownership | Status |
|---|---|---|
| 01 | TeX execution: document/token_machine.* | Implemented; isolated sanitizer test reported passing, integration pending |
| 02 | SDK and C ABI: new SDK-specific files | Implemented; isolated C11 test reported passing, integration pending |
| 03 | LibMeta integration: isolated integration files | Implemented; isolated test reported passing, integration pending |
| 04 | QuoinLaTeX: latex/format.cpp and format tests | Implemented; isolated test reported passing, integration pending |
| 05 | Document math: document/math.cpp and math-specific tests | Implemented; isolated sanitizer test reported passing, integration pending |
| 06 | OpenType math fonts: new fonts/math-specific files | Implemented; isolated sanitizer test reported passing, integration pending |
| 07 | Paragraph and page layout: document/layout.cpp and layout tests | Implemented; isolated test reported passing, integration pending |
| 08 | Unicode and typography: isolated internationalization files | Implemented; isolated test reported passing, integration pending |
| 09 | QuoinPS math and serialization: postscript/ | Implemented; isolated test passed, build integration pending |
| 10 | Publishing: document/render.cpp and output tests | Implemented; isolated tests reported passing, integration pending |
| 11 | Runtime and package adapters: integrations/ and extensions-specific files | Implemented; isolated test reported passing, integration pending |
| 12 | Quality, benchmarks, release tooling: isolated test/tool files | Implemented; standalone smoke and benchmark reported passing |

Integration, full verification, commit and push remain pending.

Worker 09: MathML escapes carriage returns and rejects XML-forbidden U+FFFE
and U+FFFF; `postscript/tests/semantic-math.cpp` checks serialization and
metadata round trips. Independently compiled and passed with C++20 and
`-Wall -Wextra -Werror`. This does not establish full MathML or PostScript
conformance.

Worker 04 reports format additions and a passing isolated test. The existing
document test failed to locate regular, bold and italic fonts in its run.
Worker 08 reports an ICU-backed bidi and segmentation adapter with passing
isolated tests; connecting it to layout and the build remains outstanding.
Worker 03 reports a positional LibMeta structural-template adapter with budget
tests; it does not implement token-level macros or per-command budgets.
Worker 10 reports XML input validation in the renderer and independent XML
parsing of XHTML and EPUB fixtures; full format conformance is not established.
Worker 01 reports checked count multiplication/division and scope validation;
full TeX numeric scanning and integer-range compatibility remain unsupported.
Worker 02 reports a versioned plain-engine C ABI; callbacks, custom font
configuration and AST access are not yet exposed.
Worker 05 reports bounded, validated document math conversion; the QuoinPS
tree currently cannot retain source spans.
Worker 06 reports a standalone OpenType MATH constants reader, not yet
connected to layout; device and variation adjustments are unsupported.
Worker 11 reports an opt-in QMR adapter; templates execute trusted Lua and
interpolations are not TeX-escaped. Package management remains unimplemented.
Worker 07 reports a line-width boundary fix with and without SMT verification.
Worker 12 reports a passing installed-consumer smoke test and 5.54 ms median
for 10 whole-process HTML runs on its Release build (4.20–12.21 ms range).

Principal integration: CMake and POSIX make include the new C ABI; CMake
registers nine new tests. With CCAMR disabled, the CMake build succeeds and
ten of eleven tests pass. The format test fails because the available
Liberation fallback lacks a Persian glyph. Font fallback by script is still
needed. Standalone Unicode, OpenType MATH and QMR adapters are not connected
to the document pipeline. A separate POSIX make build with CCAMR disabled
also succeeds. No commit or push was made while integration remains incomplete.

## Follow-up assignments

The next implementation pass has separate workers for Unicode integration,
OpenType math integration, QMR integration, font fallback, C ABI coverage,
TeX, LaTeX, layout, packages, accessibility, conformance, and release
verification. Each owned only its assigned files; the principal coordinates
shared interfaces and build files. All twelve have reported.

- Layout follow-up: a standalone optimal-breaks helper and exhaustive-graph
  regression test were reported passing with sanitizers. It is not yet wired
  to shaping, Unicode boundaries, line costs, or SMT verification.
- TeX follow-up: `\string` was implemented and reported tested against a
  reference TeX for several cases; configurable `\escapechar` and general
  expansion inside `\csname` remain unsupported.
- LaTeX follow-up: math environments and fraction aliases were reported
  passing isolated format tests; math-style and numbering compatibility
  remains limited.
- Package follow-up: a standalone exact-version dependency resolver was
  reported tested. Discovery, authentication, installation, execution and
  compiler integration remain unimplemented.
- QMR follow-up: opt-in CLI support was tested end to end, including rejection
  in disabled builds. CMake wiring is available; SDK installation and POSIX
  make integration remain pending. Templates are trusted and values are not
  TeX-escaped.
- OpenType follow-up: a tested opt-in font-aware math bridge handles atoms,
  rows, fractions and scripts. It remains disconnected and rejects radicals,
  roots, stacks and fences.
- Accessibility follow-up: HTML contents and EPUB navigation semantics were
  improved and reported validated; PDF remains untagged and EPUB navigation
  remains flat.
- Release verification follow-up: GCC Release build and install-consumer
  smoke passed; 10/11 CTests passed in a concurrently changing tree, with a
  Persian glyph failure. A Millstone dynamic-loader compiler warning remains
  uninvestigated. This was not a clean-checkout run.
- Unicode follow-up: a tested paragraph-bidi/style-run bridge is available;
  document layout, font fallback and shaping are not yet wired to it.
- Conformance follow-up: a focused differential and format-checking suite
  reported 10 passes against installed references, not broad conformance.
- C ABI follow-up: reusable options and capability/status queries were added;
  callbacks, detailed non-compilation diagnostics and several SDK services
  remain unavailable through C.
- Font follow-up: fallback is now used by paged layout. Its font search uses
  standalone system TTF files, not Fontconfig preferences or collections;
  a missing glyph after shaping still fails rather than retrying.

Latest principal verification on the working tree: the normal CMake build
with CCAMR disabled passes all 11 registered tests, including the formerly
failing multilingual format test. An optional QMR-enabled CMake build and
its CLI integration test also pass. QMR remains off by default and executes
trusted Lua. These runs are not clean-checkout or full conformance evidence.
