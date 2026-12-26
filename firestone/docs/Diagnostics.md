# LibDiag: structured compiler diagnostics and repair

LibDiag is a C++17 header-only subsystem under `firestone::diag`. Link
`Firestone::diag` and include `<libdiag/LibDiag.hpp>`, or include individual
headers. It is also exported by `<Firestone.hpp>`. It does not own a compiler,
write to disk, perform language-specific type inference, or silently apply
a compiler's recovery actions.

## Four interfaces

| Interface | Purpose |
| --- | --- |
| `info(message, span)` | Context, origin, explanation or other non-editing evidence. |
| `suggest(explanation, alternatives)` | Human advice, optionally with independently selectable fixes. |
| `fix(explanation, edits, applicability)` | A checked, concrete source edit transaction; preview or explicitly apply it. |
| `RepairEngine::repair(sources, diagnostic, limits)` | Generate, validate and rank candidates using registered providers and validators. |

A diagnostic can carry several fixes or suggestions. Alternatives are mutually
exclusive by convention; do not concatenate them. Severity identifies the
problem; applicability identifies how confidently a change can be applied.
A fatal diagnostic can have an uncertain suggestion.

## Basic use

```cpp
#include <libdiag/LibDiag.hpp>
#include <iostream>

int main() {
    using namespace firestone::diag;
    SourceManager sources;
    sources.add("main.c", "int x = 1");
    SourceSpan end{"main.c", 9, 9}; // half-open byte range

    DiagnosticEngine engine;
    engine.registry().add({
        "parser.semicolon", Severity::Error, "missing semicolon",
        "parser", "language manual: declarations"
    });
    engine.add_consumer([&](const Diagnostic& d) {
        std::cerr << render_text(d, sources);
    });

    auto d = engine.registry().create("parser.semicolon", {}, end);
    d.label({"main.c", 0, 9}, "declaration")
     .info(info("A declaration ends with a semicolon."))
     .suggest(suggest("Check the end of the declaration."))
     .fix(fix("Insert semicolon", {make_edit(sources, end, ";")},
              Applicability::MachineApplicable));
    engine.emit(d);

    // Explicit, in-memory only. Calling emit() never applies an edit.
    auto preview = preview_fix(sources, d.fixes.front());
    if (preview)
        std::cout << preview.sources->file("main.c").text() << '\n';
    return 0;
}
```

## Source snapshots and edit transactions

- File IDs are nonempty strings chosen by the host; they need not be paths.
- Offsets are **half-open byte ranges**, and locations are one-based line and
  byte column, not display cells, Unicode characters, or LSP UTF-16 columns.
  LF defines line boundaries; CRLF is removed from displayed line contents.
- An empty span inserts, an empty replacement deletes, and a nonempty
  replacement substitutes. Use `make_edit` against the current buffer.
- Source buffers are immutable, reference-counted snapshots. Edits retain their
  original buffer, file revision and expected slice. This rejects stale edits
  even on divergent copies having the same revision number. Distinct buffers
  with identical full bytes and revision are equivalent. Views from
  `SourceFile::line` or `SourceManager::slice` are borrowed; retain the
  corresponding snapshot if needed across source mutation.
- `preview_edits` validates every edit against the same snapshot, detects
  invalid ranges, revision or snapshot mismatches, expected-text mismatches,
  conflicts, and no-op edits. Nonempty adjacent edits are legal; an insertion
  at either boundary of another edit is rejected to avoid ambiguous ordering.
  Multi-file edits are all-or-nothing. The result holds a new source manager;
  the input remains unchanged. Each changed file gets one revision increment.
- `apply_edits` commits the same transaction in memory, explicitly.
  `apply_fix` defaults to machine-applicable fixes only. Pass
  `allow_uncertain=true` to apply a user-selected uncertain fix; a placeholder
  must first be resolved into concrete edits. No API writes files.
- JSON describes edits using file, range, revision, expected and replacement;
  it intentionally omits the retained full-source snapshot. Line and column
  are omitted for edits that do not match the rendered source snapshot. A
  transport host must retain its original source version, verify it against the current
  document, and rebind edits to that version with `make_edit`. Do not rebind
  stale suggestions blindly. Binary source is supported for byte editing;
  JSON rejects invalid UTF-8 rather than silently corrupting bytes.

## Diagnostic engine

`DiagnosticRegistry` holds stable codes, titles, default severity, category
and documentation. `create` and `report` require a registered code; `emit`
also accepts diagnostics supplied directly by frontends or adapters. A
diagnostic includes an optional primary span, labels, information, fixes,
suggestions, ordered path events and provenance frames. The engine is not an
AST, parser or path analyzer; frontends fill those fields.

`DiagnosticPolicy` supports minimum severity, per-code suppression or severity
overrides, warnings-as-errors, deduplication and a maximum accepted-report
count. Filtering and severity remapping are explicit. Deduplication compares
every field, so distinct suggestions or evidence sharing a position survive.
`emit` returns Accepted, Suppressed, Duplicate or Limit. Counts include
accepted error/fatal reports, suppressed, duplicate and limited reports.
A host that suppresses or caps output must track its compiler's independent
success/failure state, rather than treating `has_errors()` as proof that the
program is valid. Synchronous consumers receive accepted reports. Callbacks
must not modify the engine during dispatch; consumer exceptions propagate.
`clear()` resets reports and counts, not configuration.

`render_text` produces human-readable reports with byte locations; it does
not claim visual caret alignment for multibyte source. `render_json` emits
valid JSON for diagnostics and repair reports with structured ranges, edits,
suggestions, path/provenance, validation status and errors. It uses byte
coordinates, not the LSP wire format. A CLI, IDE or LSP server is a host
consumer, not a dependency of LibDiag.

## Repair extension SDK

`RepairProvider` receives the original project snapshot, triggering diagnostic
and remaining candidate budget. It returns candidates with an ID, a concrete
fix and a nonnegative cost. Providers can wrap rule-based transformations,
AST rewrites, edit distance, a constraint solver, LibSynth or Syren. The
built-in `diagnostic_fix_provider()` exposes diagnostic fix-its and each
suggestion alternative separately.

`RepairValidator` receives the unchanged and candidate source managers,
triggering diagnostic and candidate. Return `Pass`, `Fail` or `Unknown`,
with an explanation. For example, a compiler adapter can parse and type-check
the modified snapshot, compare interfaces and execute regression checks in
its own controlled environment.

```cpp
using namespace firestone::diag;

RepairReport run_repairs(const SourceManager& sources, const Diagnostic& d,
                         RepairProvider extra_method, RepairValidator compile,
                         RepairValidator tests) {
    RepairEngine repairs;
    repairs.add_provider("fixits", diagnostic_fix_provider());
    repairs.add_provider("external-method", std::move(extra_method));
    repairs.add_validator("compile", std::move(compile));
    repairs.add_validator("regression", std::move(tests));
    return repairs.repair(sources, d, {64, 128});
}
```

A malformed edit or failed validator is Rejected; missing validators means
Unverified; an Unknown result or insufficient budget is Inconclusive.
Validated means every configured validator passed, **not** that the patch is
proved correct for all inputs. Provider and validator exceptions are recorded
as issues or Unknown, never as success. Validation stops on known failure.
Reports are stably ranked by evidence state, cost, edit count and replaced
plus inserted bytes, in that order. The original source is not mutated.
Candidate and callback budgets limit adopted candidates and validator calls;
the limit flags indicate exhaustion (candidate limit may mean truncation).
The trusted provider must respect its advisory budget, and hosts must impose
appropriate resource/time limits on expensive callbacks externally. The
ordering is deterministic for deterministic providers; the engine is not a
sandbox, scheduler, compiler or test runner. Callbacks may not modify the
engine during dispatch. New providers and validators register independently.

`validate` evaluates one chosen candidate. `apply_repair` revalidates the
candidate against the current source, requires all configured validators to
pass and honors applicability. It commits the validated snapshot only if the
live project still matches the input used for validation. A change during
validation makes application inconclusive. The caller must synchronize
concurrent source access. The result includes the evidence and whether
the edit was committed in memory.

## Compatibility adapters

`Adapters.hpp` converts LibFront diagnostics (source spans), LibIR/LibSema
diagnostics (optional node/instruction-to-span resolver), and LibLR
diagnostic actions. The adapters preserve existing component ABI/API.
LibLR silent recovery stays silent. Byte recovery patches only become
uncertain fix-its when the source bytes match the caller's current buffer;
token patches need a frontend-owned token-to-byte mapping. Recovery never
silently edits the user's source.

## Headers

| Header | Responsibility |
| --- | --- |
| SourceSpan.hpp | Byte ranges and line/column location |
| SourceManager.hpp | Owned, immutable versioned source buffers |
| TextEdit.hpp | Checked multi-file edit transactions |
| Info.hpp | Labels and information |
| Suggestion.hpp | Advice and alternative fixes |
| FixIt.hpp | Concrete fix-its and applicability |
| Diagnostic.hpp | Structured diagnostic and fluent construction |
| DiagnosticPath.hpp | Ordered analyzer path events |
| DiagnosticProvenance.hpp | Macro/constraint/lowering provenance |
| DiagnosticRegistry.hpp | Diagnostic descriptors and initialization |
| DiagnosticPolicy.hpp | Filtering, severity and limits |
| DiagnosticDeduplication.hpp | Exact diagnostic equality |
| DiagnosticConsumer.hpp | Synchronous sink interface |
| DiagnosticEngine.hpp | Reporting, counters and dispatch |
| RepairCandidate.hpp | Candidate and validation evidence data |
| RepairRanking.hpp | Stable ranking and edit cost |
| RepairEngine.hpp | Provider/validator extension API, bounded search dispatch |
| DiagnosticRenderer.hpp | Plain text rendering |
| JsonRenderer.hpp | Structured JSON output |
| Adapters.hpp | LibFront/LibIR/LibLR compatibility |
| LibDiag.hpp | Component umbrella |

## Build and regression tests

From the repository root:

```sh
cmake -S firestone -B build-diag -DFIRESTONE_BUILD_TESTS=ON
cmake --build build-diag --target firestone_diag_test
ctest --test-dir build-diag -R '^firestone\.diag$' --output-on-failure
```

The regression suite exercises source locations, revision and snapshot
validation, multi-file rollback, exhaustive small-range edit conflicts,
diagnostic policy, renderers, adapters, provider/validator failures and
budgets, and actual LibLR parsing of candidate repairs. The install-consumer
suite also links against the exported `Firestone::diag` target.
