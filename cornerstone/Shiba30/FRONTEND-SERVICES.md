# Extensible frontend services

Shiba30 is a frontend, not a native compiler/backend. A session owns a syntax
tree, preprocessing and source provenance, a selected semantic provider,
diagnostics and speculative code repairs. Consumers decide what to do with
its results. Existing parse-only clients remain parse-only.

## Model selection and lifecycle

Include `<shiba30_semantic.h>` from C or `<shiba30/semantic.hpp>` from C++20.
No native code generation or machine target is needed. The built-in provider
is named `c23`; `sh_set_semantic_analysis(ctx,1)` preserves the old opt-in
behavior and `sh_semantic_select(ctx,"c23")` explicitly selects it. A custom
parser can select a custom provider instead. The direct prepared-C entry point
still parses C, while `sh_compile` uses the session's selected parser.

A provider runs synchronously on the immutable AST. It publishes types,
resolved declaration identities and visible-name information via the C API.
Additional named semantic rules run in registration order after the model,
unless an earlier check rejected the input. They use the same publication
interface. The default C23 model's four native services (binding/type
checking, control constraints, constants/layout, and flow) can also be
replaced independently with `sh_semantic_set_stage` or
`session::semantic_stage`. Restoring a slot selects its shipped service.
Replacement services are responsible for downstream facts; when they
cannot establish a requirement they return INCOMPLETE. The native C23
binder/type checker is combined to preserve declarator and scope semantics.
Provider and rule user pointers are borrowed; the session owns
the registry, not the associated user data. C++ session methods retain
their callback objects. Callback errors cannot cross the C ABI. Provider
callbacks are trusted and must not edit the AST or re-enter the compiler.
Desugaring and AST transformations remain separate services.

```cpp
#include <shiba30/semantic.hpp>
using namespace shiba30;
int main() {
    session s;
    s.register_semantic_model("my-model", [](translation tree) {
        for (auto id : tree.find("number")) {
            sh_semantic_type type{"int", 0, 0, 0, 0, 0};
            if (!sh_semantic_publish_type(tree.native(), id, &type))
                return SH_SEMANTIC_INVALID;
        }
        // This demonstrates fact publication, not a complete language model.
        return SH_SEMANTIC_INCOMPLETE;
    }).set_semantic_model("my-model");
    auto unit = s.parse("int x=1;");
    semantic_model snapshot(unit);
    return snapshot.status() == SH_SEMANTIC_INCOMPLETE ? 0 : 1;
}
```

`sh_semantic_status` distinguishes not-run, checked, invalid, incomplete and
stale. Checked means the selected model's implemented checks finished, **not**
a guarantee of exhaustive C23 conformance. Incomplete means the provider
explicitly could not establish a needed fact. For inspection tools, incomplete
analysis can still produce syntax and partial semantic facts. Clients that
require checked semantics must check the status. AST mutation invalidates
the revision. Query APIs do not expose stale facts. A pipeline rechecks the
current revision before adaptation/serialization and after analysis or
transform passes. The initial extension-desugaring callbacks run once, not
again for every revision. A C++ `semantic_model` is an owned projection of
the native result, including types and resolved identity, rather than a second
syntax-driven checker. Constructing it explicitly requests analysis when the
session has only parsed. Explicit `sh_semantic_analyze` does not destroy the AST
on rejection; failed normal compile/parse retains structured diagnostics but
continues the existing behavior of clearing AST/output.

The native C23 provider uses target integer widths, Weighstone CCINT exact
integer computations, Firestone type layout helpers and LibSema return-path
checking, and Wetstone control-flow analysis. Firestone types/IR do not by
themselves represent C nominal tag identity, qualifiers, storage, declarators,
and declaration namespaces; those C-specific rules live in the shipped
provider. The scalar SDK type is intentionally a projection, not a complete
C type encoding. Low-level semantic type spelling and identity are available
through `sh_semantic_type_at` and `sh_semantic_declaration`.

The target profile controls ordinary integer/pointer widths and plain char
signedness, without requiring a target code emitter. The additive C23 ABI
model exposes a recursive, revision-local type graph, parameter signatures,
declaration linkage/storage, scalar representations and natural struct/union
layouts (including literal-bound arrays, flexible tails and explicit literal
alignment). It does not infer a record policy from widths alone. Typed
`sizeof`/`alignof` and target-width integer constant operations use these
facts; straightforward computed array extents resolve after the existing
constant/control analyses. See [the C23 ABI handoff](semantic/README.md#c23-compiler-handoff)
for configuration, supported layout rules and query semantics.

Complex ABI-dependent record/union packing, bit-field placement, arbitrary
nonliteral alignment and nested aggregate extent resolution, floating-point
formats/constant arithmetic, complete variadic/function compatibility,
cross-unit linkage and all C23 constant-expression rules remain open. Exact
integer folding is bounded at 4096 bits; scoped named integer values used
by the control checker are limited to its represented value domain. Treat
unsupported or unmodeled facts conservatively.

## Diagnostics and messages

Include `<shiba30_diag.h>` or `<shiba30/diagnostic_engine.hpp>`.
The C ABI exposes stable codes, severity, physical byte spans where known,
logical file/line where available, a descriptor catalog and text/JSON
rendering. LibDiag owns the versioned physical input snapshot, diagnostic
registry, severity policy and rendering. Register a descriptor, configure
its localized message templates and choose a locale. Templates support
numbered arguments (`{0}`) and escaped braces; fallback is the English
template, then the descriptor title. Explicit report messages are never
silently rewritten. Clients may attach observers. Reporting errors remains
independent of filtering, deduplication and output limits; user consumers may
not recursively emit/mutate through the callback.

Built-in lexical/syntax/preprocessing/semantic failures retain the previous
`sh_error` compatibility interface. Structured records survive normal failed
translations. They are reset before the next input. Semantic-origin records
are invalidated on reanalysis. `sh_diag_report` and
`sh_diag_report_message` expose the catalog to external components.
`sh_semantic_emit` emits a diagnostic from a provider or script analysis
pass, without needing a registered descriptor; its hard errors reject the
translation. For registered descriptors, `sh_diag_report_details` and
`diagnostic_engine::report_details` supply labels, contextual information,
advice, concrete fixes, and mutually exclusive suggested alternatives.
LibDiag binds each edit to the source snapshot and rejects conflicting or
invalid edits before publication. Attached fixes become candidates of the
built-in repair provider; rendering does not apply them. Use the same code
across locales. Built-in constraints still
stop at the first supported semantic error; the catalog is extensible but a
complete localized catalog for all C23 errors is not shipped.

AST offsets refer to prepared source. Physical spans are only attached for
byte-identical input, or unambiguous identity-token mapping without
directives, macros or splicing. Logical origin information is retained for
other reports; macro expansion, generated code and includes are not guessed
as editable original text. This is intentionally conservative pending full
preprocessor spelling/expansion provenance.

## Repairs

Include `<shiba30_repair.h>` or `<shiba30/repair_engine.hpp>`.
Built-in providers use LibRepair's rule bank for expected punctuation and
scope-aware typo search. LibDiag owns candidate validation, ranking and
transaction preview. A frontend replay validator reparses original and
candidate text with equivalent built-in settings in a fresh context. It
requires the target report to be removed and the candidate to have no errors;
incomplete semantic validation is unknown. Configuration that cannot be
faithfully replayed without running custom callbacks or obtaining resources
is also unknown. Clients may add separate repair providers and validators;
the library never auto-applies a candidate or writes files. Proof of intent
or semantic equivalence requires additional evidence and is not implied by
successful parsing. Results become stale after source or semantic revision
changes. Preview explicitly, then let the embedding application decide
whether to apply edits.

```cpp
#include <shiba30/diagnostic_engine.hpp>
#include <shiba30/repair_engine.hpp>
#include <iostream>
using namespace shiba30;
int main() {
    session s;
    s.semantics();
    try { s.parse("int f(int value){return vaule;}", "demo.c"); }
    catch (const error&) {
        diagnostic_engine diagnostics(s.native());
        repair_engine repairs(s);
        if (!diagnostics.size()) return 1;
        auto report = repairs.generate(0);
        for (size_t i = 0; i < report.candidates.size(); ++i)
            std::cout << report.candidates[i].explanation << "\n"
                      << repairs.preview(i) << "\n";
    }
}
```

Additional extension APIs are described in [Semantic scripts](SEMANTIC-SCRIPTS.md)
[Firestone frontend bridge](FIRESTONE-FRONT.md), and
[Advanced repair providers](ADVANCED-REPAIR.md). The optional Firestone
headers require the corresponding Firestone SDK includes in the consumer.
The basic C and C++ frontend interfaces do not require exposing Firestone
C++ types in Shiba30's public C ABI.
