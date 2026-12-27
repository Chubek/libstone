# Project frontend and incremental query SDK

`<shiba30/project.hpp>` adds a project engine above the native profile SDK.
It is an embeddable data model, not a filesystem build system or compiler
backend. Link `Shiba30::sdk` and the platform thread library.

```cpp
#include <shiba30/frontend.hpp>
#include <shiba30/project.hpp>

namespace project = shiba30::project;
shiba30::frontend::options options;
options.semantic = true;
project::workspace workspace(
    project::registry_compiler(shiba30::frontend::core_registry(), options));
auto dep = workspace.put("dep.c", "dep", "c23", "int dep(void){return 1;}");
auto main = workspace.put("main.c", "main", "c23", "int main(void){return 0;}");
workspace.set_imports(main, {"dep"});
auto checked = workspace.query(main);
if (!checked->frontend.ok)
    for (auto& d : checked->frontend.diagnostics)
        /* application renders owning diagnostic record */;
auto snapshot = workspace.view();
auto current = workspace.query_many({main, dep}, 2);
```

Source IDs identify modules, not transient compiler handles. They remain stable
across updates and explicit renames; erased IDs are never reallocated. Paths
and module names are exact caller-resolved identities. Duplicate module names,
dangling dependencies and removal of an imported module are rejected. Cyclic
dependency graphs are finite, and profile semantics decide whether a cycle is
legal. The caller or a language-specific import-discovery callback supplies
imports. A result with newly discovered imports is marked noncurrent and is
never cached; `reconcile(result)` atomically installs discoveries from the exact
dependency snapshot, after which the caller queries again.

A query caches the immutable translation, diagnostic records, typed facts,
declaration links and stable node IDs by source revision, transitive dependency
revisions, and compiler generation. Source changes invalidate reverse import
dependents, not unrelated modules. An in-flight query that observes a conflicting
edit or configuration change cannot publish stale products. Results already
held by the user remain valid as historical snapshots. AST native IDs are
translation-local: editor clients should use `stable_node::id` and
`analysis::at(original_byte_offset)`, which only consults exact mapped original
spans. Stable identity reconciliation interns exact structural descriptions,
reuses unique equal subtrees, and allocates fresh IDs when ambiguous duplicates
move. IDs are not semantic identities or guarantees of persistent meaning.

## Snapshot persistence

```cpp
project::snapshot_io::save(output_stream, workspace.view());
auto restored = project::workspace::restore(
    project::snapshot_io::load(input_stream),
    project::registry_compiler(shiba30::frontend::core_registry(), options));
```

The versioned length-prefixed binary format preserves source/module IDs, source
bytes, revisions, import edges and the monotonic source allocation counter.
Loading validates lengths, duplicate identities, graph targets, revisions and
trailing bytes, with a default 256 MiB aggregate string budget. It does not
contain executable providers, native contexts or serialized AST IDs. Reattach
a trusted compiler explicitly on restoration; analysis memoization and AST
identities restart. Source names have a 4096-byte bound and each source has a
64 MiB bound. Persistence uses caller-owned streams and never opens files.

## Profile compiler contract and incremental processing

The default `registry_compiler` adapter uses fresh actual Shiba30 contexts,
AST output to memory, disables preprocessing, scripts, system includes and
import directives. This conservative adapter is useful for editor buffers of
prepared code, and does not resolve C includes or implement intermodule linking.
For a language's complete project semantics, provide a `project::compiler`
callback receiving the immutable snapshot, source ID and stop token. The
callback must read only the source and its declared transitive closure and be
deterministic for its installed configuration; use `configure` to replace or
invalidate the compiler when its external configuration changes. Native
providers and their dependency resolution remain trusted application code.
Do not declare concurrency safe for stateful external/native services unless
their contracts permit independent simultaneous contexts.

An `incremental_compiler` additionally receives a previous immutable analysis
when available, the exact changed range (longest shared prefix/suffix), and
whether dependency revisions or the root's direct import edges changed. The provider may maintain a memoized lexer
or parser state in `frontend_result::incremental_state`, or conservatively rebuild.
An opt-in implementation in `<shiba30/project_incremental.hpp>` provides actual
incremental lex/parse reuse for languages with independently checkable source
partitions:

```cpp
project::workspace independent(project::partitioned_compiler(
    project::lines,
    [](const project::snapshot& snapshot, project::source_id unit,
       std::string_view fragment, std::stop_token cancel) {
        // Use the profile's actual fragment lexer/parser/model, returning an
        // owning project::frontend_result (project::capture can copy a translation).
        return compile_independent_statement(snapshot, unit, fragment, cancel);
    }));
```

The splitter must produce ordered, complete source coverage and valid language
reset boundaries. A fragment's parser may not depend on surrounding text,
absolute offsets or undeclared resources; cross-fragment binding must not be
claimed. Identical immutable fragment products are reused on edits, while
changed fragments are rebuilt. Dependency revision or direct import changes discard the reuse
cache. Ast nodes, declaration IDs, original spans and diagnostics are remapped
into the aggregate source; nested native diagnostic detail JSON with local
offsets is not copied. The adapter reports `partition_statistics` for actual
reused/rebuilt counts. Native C23 and Scheme are not partitioned languages:
their shipped registry adapters still reparse the whole affected file. The
incremental callback is the integration point for future parser-specific
state machines, checkpoints or syntax forests.

## Editor transactions, cancellation and parallel queries

`project::prepare(snapshot, guarded_edits)` validates revision, expected bytes,
bounds, overlap and ambiguity and returns an untouched before/after preview.
`workspace.commit(preview)` performs compare-and-swap on the entire current
project; stale or conflicting previews never modify any document. It changes
in-memory source buffers only, not disk. Callers must separately implement
editor buffer/disk persistence. Diagnostic products and checked cross-file
repair use the same transaction primitives.

`query(source, stop_token)` and `query_many(sources, jobs, stop_token)` accept
cooperative cancellation, checked at native callback boundaries, AST traversal,
and before cache publication. A non-cooperative native parser cannot be
interrupted mid-call. Parallel compilation is explicitly opted in on the
workspace, capped at 16 concurrent queries, and isolated from unsafe compiler
callbacks. Bulk queries reject project revision changes rather than silently
returning mixed-version products.

The SDK does not implement a full JSON-RPC server or a background filesystem
watcher. It supplies the stable project query/transaction layer for LSP servers,
IDEs, compilers, and custom tools. Actual regression tests are in
`tests/project.cpp`.
