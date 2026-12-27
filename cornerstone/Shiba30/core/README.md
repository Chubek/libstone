# ShibaCore: language-neutral frontend composition

ShibaCore is a C++20 orchestration layer over Shiba30's existing version-1 C ABI.
It does not contain a second parser or a native code generator. It composes
named, independently implemented frontend services, using a fresh `sh_context`
for each translation. The old C API, C23 parser and CLI defaults remain
available without selecting a profile.

## SDK and ownership

- `<shiba30/frontend_core.hpp>` defines the profile registry and its
  language-neutral `language_neutral_registry()` factory. That factory installs
  the abstract `ShibaCore` profile, diagnostics and repair infrastructure, but
  **no concrete language**.
- `<shiba30/frontend_manifest.hpp>` loads the shipped profiles through
  `standard_registry()` and lets callers add profiles with `load_manifest()`.
- `<shiba30/frontend.hpp>` keeps `core_registry()` for header-only callers.
  Direct inclusion of `<shiba30/frontend_c23.hpp>` is deprecated.

A registry is a catalog of **immutable service descriptors** and profile
specifications. Registration/validation can be separate from translation.
The resolved plan and translation retain the descriptors by shared ownership;
callbacks captured by a descriptor live through native context destruction,
even if the registry is already gone. Use `service::install_scoped` and
`lifetime::make<T>` or `lifetime::hold(shared_ptr<T>)` for mutable state that
must belong to a single translation. Callbacks sharing state across
translations must provide their own synchronization. Do not retain borrowed
source, AST, callback-request, or writer pointers beyond their documented
native lifetime. Native installers are trusted application code, not a
sandbox.

The `translation` result is move-only and owns the native context. Its views
(`tree()`, `diagnostics()`, `repairs()`, `native()`) are borrowed; copy their
records for longer retention. `ok()` and `error()` report host/native stage
success or failure, and `semantic_status()` distinguishes checked, invalid,
incomplete and not-run results. A failed parse may have diagnostics but no
retained AST. Registry configuration errors detected before translation are
`profile_error` exceptions, while installer/runtime failures produce an
unsuccessful `translation`.

## Define a language

A complete language can supply a parser with the existing `SH_LANGUAGE` hook;
the hook reads prepared source (`sh_request::data`/`size`), interns its own
AST nodes with `sh_add`, and calls `sh_set_root`. No C23 AST names or syntax
are required. The callback also owns the lexing strategy used by that parser.
An AST service can enforce its own node/child contracts. A model service can
register and select a semantic provider, publish language-specific types and
bindings, and emit diagnostics. A parser-only language is explicitly
syntax-only; checking requires an explicitly selected model. Prefer a named
semantic slot; existing combined parser/model installers may explicitly select
a non-C23 model, preserving their compatibility.

```cpp
#include <shiba30/frontend.hpp>
using namespace shiba30::frontend;

// Your complete parser implementation uses the native sh_handler contract.
int parse_my_language(sh_context*, const sh_request*, void*);

registry make_language() {
    auto r = language_neutral_registry();
    r.add_service({"my.parser", role::parser, {}, [](sh_context* c) {
        return sh_register(c, SH_LANGUAGE, "my", parse_my_language, nullptr)
            && sh_set_language(c, "my");
    }});
    profile p;
    p.name = "my";
    p.base = "ShibaCore";
    p.services[role::parser] = "my.parser";
    p.preprocess = preprocessing::none;
    r.add_profile(std::move(p));
    r.validate();
    return r;
}
```

A service descriptor has a stable name, role, named installation dependencies,
and a native installer (`std::function<int(sh_context*)>`). An additional
scoped installer accepts `lifetime&`; optional source callbacks are explained
below. Semantic services typically register a whole-model callback using
`sh_semantic_register`/`sh_semantic_select`. The `binder`, `type_system`,
`control`, `constants`, and `flow` roles identify independently composable
services. The native C23 model uses its four shipped stages, including combined
binding/type checking; a new language's whole-model callback is responsible for
invoking the language-specific stages it defines. Source lexing is similarly
an interface between a parser provider and its lexer, not a global C token ABI.

## Derive a profile

`profile.base` names one base profile. An abstract base is not compilable;
a derived profile is concrete unless it declares itself abstract. The
inheritance chain is resolved oldest first:

1. A slot binding replaces the inherited primary service for the same role.
   An empty service name removes/explicitly disables the inherited slot.
2. `remove_extensions` removes named inherited additive services;
   `extensions` appends named additive services, preserving declared order.
3. An explicit preprocessing policy and semantic default replace the
   inherited value; absent values inherit it.
4. All named transitively required services are installed in stable
   dependency-first order. An implicit exclusive dependency cannot select a
   different parser/model/other exclusive slot from the profile's choice,
   or resurrect an explicitly disabled slot.

`resolve(name)` returns the actual lineage, slot map, additive extension
names, effective policies and dependency-ordered immutable descriptors.
`validate()` rejects cycles (including unused service dependencies), unknown
names, role mismatches, missing concrete parser slots, contradictory
exclusive-service dependencies and invalid custom preprocessing configuration.
Names are case-sensitive ASCII identifiers (`A-Z`, `a-z`, `0-9`, `_`, `.`,
`-`, `:`). Dependencies describe service **installation** order, not a
license to reorder frontend phases arbitrarily.

A native installer configures the context via its existing hook/pass,
semantic, diagnostic, repair, and AST APIs. For example, `role::ppx` uses
`SH_DESUGAR`; `role::analyze`, `role::transform`, and `role::lowering` can
install passes using `SH_ANALYZE`, `SH_TRANSFORM`, and `SH_ADAPT` respectively.
`role::semantic_rule` installs an immutable-tree semantic rule;
`role::diagnostics` and `role::repair` can contribute message catalogs,
consumers, advice, suggestions, repair candidates and validators. Several
additive services can share these roles. IR adapters publish/serialize a
frontend IR or a dialect; an external backend remains a separate consumer.

## Preparation and source provenance

`preprocessing::none` disables the native preprocessor. Use it for independent
parsers whose input must not undergo C-specific directive handling.
`preprocessing::c23` selects the native C preprocessor. `preprocessing::custom`
requires a `role::preprocessor` service; it invokes the native `SH_PREPARE`
hook on original input bytes and filename before parsing. A custom service
can supply a string-to-string `prepare(input, filename)` callback, or install
and select a named native `SH_PREPARE` handler (which may additionally use
`sh_prepare_map` to report copied, byte-identical physical spans).
Shiba30 independently validates ordered, non-overlapping maps against original
and returned bytes before parsing. Generated/unmapped text has no physical
fix-it location. Native identity preparation preserves the entire physical
source mapping; a nonidentity convenience callback supplies no implicit map.

Host-side `role::reader` and early `role::token_macro` services can alternatively
supply textual source callbacks. They run in that phase order, before native
input is set; all their output is treated as a distinctly named snapshot if
it differs from user input. The synthetic filename preserves the original
directory for quoted include lookup. `prepared_input()` and
`effective_filename()` identify this exact native input, while
`original_source()` and `original_filename()` identify the user-provided
snapshot. Native AST positions then refer to `tree().source()`; native
diagnostics and repairs refer to the effective input, **not automatically**
the user's pre-reader source bytes. Never apply a repair for a synthetic
snapshot directly to the original file.

For user-source edits across token-tree expansions, prefer a custom native
preparation handler with exact mapping. C23 native preprocessing and a
custom native prep handler are mutually exclusive policies; an arbitrary
composition of two preprocessors would require an explicit map-composing
service rather than translating coordinates by guesswork. `options.no_preprocess`
bypasses native preprocessing and early token macros, but not the selected
reader. Source sizes are bounded (native 64 MiB ceiling and an optional
smaller `options.input_limit` for host transformations/convenience callbacks).

## Verification

`tests/frontend_core.cpp` exercises independent custom-language parsing,
contracts, semantic type facts and rule diagnostics, checked-vs-syntax-only
translation, C23 extension inheritance/isolation, invalid profile graphs,
reader/early macro provenance, real custom-native preparation with exact
span maps, rejection of false mappings, and repair provider lifetime after
registry destruction. It links the normal `libshiba30` shared library;
there are no stand-ins for the native frontend in these tests.

## Language manifests and shipped profiles

Link `Shiba30::frontend` and include
`<shiba30/frontend_manifest.hpp>` for `standard_registry()` and `load_manifest()`. The
`shiba-front` command is the profile-aware frontend driver; the original
`shiba` and `sh_app_run` remain the C23-compatible API and CLI.
Use `--` before an input filename beginning with `-` to end option parsing.

```sh
shiba-front --list-profiles
shiba-front --describe pascal
shiba-front --profile pascal program.pas --target graph
shiba-front --profile scheme program.scm
shiba-front --profile python --require-checked program.py
shiba-front --manifest LanguageX.yaml input.txt
```

The standard registry loads `languages/*/profile.yaml` for C23, Pascal,
Scheme, Python, TypeScript, Lua, Standard ML and the `scheme-eqsat` rewrite
profile. Installed builds look in
`share/shiba30/languages` relative to the installed library layout. C23 is
available when the native C23 provider is enabled. Python, TypeScript, Lua and
Standard ML need external process support and their respective language tools
at runtime; see each profile for its requirements and scope.

Manifest paths resolve relative to the YAML file. Multiple manifests may be
loaded in order; an explicitly defined base must already exist. YAML
duplicates, unknown keys, cycles, bad paths, and invalid effective profiles
are rejected before the new registry is published. Profiles are intended
to be trusted project configuration; the external executable provider is
not a sandbox. The supported schema includes:

- `language`, `extends`, optional `abstract`, `preprocessing` (none,
  c23, custom), and `semantic` (Boolean or provider mapping).
- `services`: role to previously registered service name (empty string
  removes an inherited service). All of the core's roles can be bound.
- `syntax`: optional `lexer` (inline sequence or path to YAML rule list),
   `parser` (tria, aurocks, neotmg, process, tokens), `grammar`, `start`,
  `executable`, `plugin`, `ast` (ASDL schema path), `root_type`.
  Scannerless parsers own lexical convention. The token-only parser
  uses the selected default DFA lexer; custom native parsers can consume
  the verified stream via the SDK.
- `extensions`: `atx` entries (slot, label, keyword, exactly one of
  file/source, optional signed priority and max_tokens); `lua_stages`
  entries (phase, exactly one of file/source); `token_macros` entries
  (name, template); ordered service additions/removals (services, remove).

Token macro templates recognize `{{body}}` and `{{gensym}}`.
The latter uses one fresh generated spelling per invocation. When combined
with native C23 preprocessing the macro transform is an early source stage
and has a clearly marked synthetic snapshot. Otherwise it selects the
native custom preparation service and retains exact physical mappings for
unchanged slices. A copying preparation provider can use
`sh_prepare_map` for the same effect. Generated bytes deliberately lack
original edit spans. `sh_source_span` exposes the conservative mapping
to independent parsers (including Pascal and Scheme).

### Process-backed profiles

`syntax: {parser: process, executable: parser.py}` selects a trusted parser
executable. `semantic: {engine: process, executable: checker.py, enabled: false}`
adds an opt-in semantic checker. They receive prepared source on stdin and
write the [provider protocol](../providers/README.md) on stdout. Processes
require `SH_ALLOW_EXTERNAL`; the restricted policy rejects them. A checker
reports compiler diagnostics and status for the submitted source and does
not populate Shiba's per-node type and binding tables.

### Script-defined semantic models

Unlike a Lua analysis-stage script, `semantic: {engine: lua, file: model.lua}`
selects a whole model. The same service is available programmatically as
`script_semantic(name, engine, source, filename)`. Lua/CCAMR and Xtl/Tcl
receive the read-only native AST and must write a single JSON object using
the existing output interface, with mandatory status:

```json
{
  "status": "checked",
  "types": [{"node": 0, "spelling": "LanguageX.Integer"}],
  "declarations": [{"node": 3, "declaration": 1}],
  "visible": [{"node": 3, "name": "value"}],
  "diagnostics": [
    {"node": 3, "code": "language.rule", "message": "example", "warning": true}
  ]
}
```

Status is checked, incomplete or invalid; all other fields are optional.
Node IDs, record fields, type pointer/extent values and duplicate types
or declaration identities are validated before admission. Script result
size is bounded. An invalid provider result rejects translation rather
than masquerading as checked semantics. `--no-scripts` rejects a
script-dependent semantic model. Type spelling is a published frontend
fact, not a proof of language rules; the model implements those rules.

The provided LanguageX example uses Tria and native CCAMR Lua. Rich
semantic/type systems and IR lowerings can be supplied as registered
native services independently of any manifest-specific DSL. See the
separate verified Firestone and MLVM IR adapter documentation. They are
frontend output, not native-code generation.

### Scripted dialect IR lowering

A profile may add `frontend_ir` selecting a Lua or Tcl lowerer by
file/source, explicit `ast_contract` (kind -> min/max/optional named),
and `dialects` (namespace and operations with operand/result type lists,
explicit effects, optional literal kinds signed64/unsigned64/boolean/finite64).
The script returns JSON `{"operations":[...]}` where each operation has
`name`, `results`, `operands`, optional `literals` (lexical strings),
and exactly one reachable AST `node` origin or explicit `synthetic`
reason. Actual LibFront checks the AST contract; the adapter verifies
actual MLVM syntax, typed SSA, literal domain and effects before replacing
the frontend graph. Scripts describe operations rather than running
them. The LanguageX example includes a real custom `language_x` dialect
and lowering script. Use `--target graph` or `linear` to invoke it.
