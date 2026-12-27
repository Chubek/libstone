# Diagnostic and repair products

`<shiba30/diagnostic_products.hpp>` builds owning products from the existing
LibDiag and LibRepair native APIs. It does not replace the message catalog,
diagnostic provider, or candidate validation interfaces. Use the existing
`diagnostic_engine` to register localized messages and descriptors; use
`repair_engine` to install independent candidate generators and validators,
including the existing LibSynth and LibProof bridges.

```cpp
auto result = registry.compile("c23", user_text, "project.c", options);
auto diagnostics = shiba30::products::capture(result, true);
// capture(result, true, 0) generates only for the first diagnostic.
std::cout << shiba30::products::render_json(diagnostics);
std::cout << shiba30::products::render_lsp(diagnostics, editor_document_version);
```

The `shiba.frontend.diagnostics/1` format includes the exact semantic status,
translation error/status, native LibDiag information, labels, suggestions and
fix-it alternatives, repair previews and their independent validation evidence.
Capture performs no edits. Repair generation is globally bounded to 32
diagnostics and 256 candidates (32 per diagnostic) with 128 native validation
calls per diagnostic and at most 64 MiB total retained preview bytes; native
provider issues and exhausted budgets are reported. Generated/synthetic reader
snapshots are identified, original physical locations and edit guards are
removed, and native detail objects are retained as contextual information about
that effective snapshot only. Guarded edit bytes include exact hexadecimal
forms so malformed UTF-8 cannot be accidentally transformed by JSON rendering.

`render_lsp` emits a versioned transport envelope containing standard
PublishDiagnosticsParams and CodeAction objects (not raw JSON-RPC framing).
A language-server client can forward those members directly. The envelope also
preserves unlocated reports, since LSP diagnostic ranges are mandatory and
Shiba30 does not invent a location. A validated, machine-applicable candidate
receives a versioned WorkspaceEdit only if:

- its diagnostic and edits refer to the unchanged original physical snapshot,
- an editor document version is explicitly provided,
- every range maps to valid UTF-16 code-unit positions and replacement UTF-8,
- source guards and edit conflict checks succeed.

Otherwise the code action is disabled and remains an explicit preview with
evidence. The transport handles supplementary Unicode scalars, CRLF and LF
without treating UTF-8 bytes as UTF-16 units. A byte offset in the middle of
a scalar or CRLF is not representable and receives no arbitrary nearby range.
Clients supplying a document version assert that it identifies the same bytes
they passed to Shiba30; it is not Shiba30's internal source revision.

## Project-wide code repair

Independent project providers use `project_repair_engine::provider` to offer
`project_proposal` transactions across source IDs and exact revision/byte guards.
A proposal names a diagnostic target (source, code, message, optional span)
and one or more edits. The engine first reproduces the original diagnostic
against the immutable unchanged project. It validates every affected module
and reverse import dependent in a preview using the project's actual compiler,
and requires complete checked semantics with no remaining errors or target
diagnostic. Changed import discovery, unchecked/incomplete semantics,
superseded source/configuration and unknown validators yield inconclusive
evidence. Conflicts and rejected frontends yield rejected evidence. Custom
`project_validator` callbacks may supply independent proof, testing or other
checks; their results cannot override a failing or unknown check.

```cpp
namespace products = shiba30::products;
products::project_repair_engine engine;
auto proposal = /* guarded multi-document candidate */;
auto target = /* source ID and diagnostic code */;
auto evaluated = engine.evaluate(workspace, proposal, target);
std::cout << products::render_json(evaluated);
if (explicit_user_approval && evaluated.state() == SH_REPAIR_VALIDATED)
    evaluated.commit(workspace); // atomic in-memory compare-and-swap only
```

A successful result establishes frontend acceptance relative to the selected
semantic providers, not program behavior, user intention, or standards
conformance. Validation never changes state. The explicit commit checks both
project revision and compiler generation again. A client can use
`lsp_workspace_edit(snapshot, guarded_edits, client_versions)` to derive a
versioned multi-document edit, but the client must separately use revision and
expected-byte guards when applying that edit and decide whether evidence is
sufficient.

## Recovery

Profiles can implement tolerant readers/parsers and report multiple independent
diagnostics through LibDiag. `recover_fragments` is an additional conservative
recovery-probe API: a profile supplies only syntactically independent original
source fragments and an owning compiler callback. At most 128 fragments/2048
reports are collected; exact physical positions are remapped, and synthetic
locations remain unlocated. Reports are marked with `recovery.` codes. Such
secondary probes never turn a failed whole-file parse into semantic success.
The native C23 parser still stops on its first hard error; arbitrary C23
panic-mode recovery is not inferred by splitting source at punctuation.

See `tests/diagnostics_products.cpp` for native frontend diagnostics, generated
reader provenance, UTF-16 range and versioned LSP edit assertions, guarded
cross-file repair, rejection and inconclusive evidence.
