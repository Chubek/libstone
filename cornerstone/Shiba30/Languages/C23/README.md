# C23 reference language profile

The `c23` profile is the shipped reference derivation of `ShibaCore`. It
reuses the existing Shiba30 implementation directly (its lexer/parser,
preprocessor, Firestone-backed semantic model, diagnostic catalog, repair
engine and native AST representation) instead of duplicating C semantics.
`<shiba30/frontend_c23.hpp>` contains the profile's registration code;
`<shiba30/frontend.hpp>` installs it by default via `core_registry()`.

| Role | Service |
|---|---|
| Reader | Default input bytes |
| Preprocessor | `c23.preprocessor` |
| Parser | `c23.parser` (native C lexer/parser) |
| Semantic model | `c23.semantic` |
| Combined binding/types | `c23.binding-types` |
| Control | `c23.control` |
| Constants | `c23.constants` |
| Flow | `c23.flow` |
| Diagnostics | inherited `core.diagnostics` |
| Repair | inherited `core.repair` |

As with the legacy ABI, the default is parse-only. Set `options.semantic`
to `true` for the shipped constraint checks, or derive a checked profile by
setting `profile.semantic_default = true`. Native C23 completeness and
analysis limitations are unchanged by profile composition; a checked result
means the selected model completed its checks, not a proof of all C23
conformance. Replacing a model, parser or semantic stage is explicit; a
replacement parser cannot silently inherit incompatible C23 semantic-stage
dependencies. A concrete non-C frontend should generally derive from
`ShibaCore`, not from `c23`.

`example.cpp` demonstrates installation and a checked derivative without any
native code generation. AST, diagnostics, optional graph/linear IR and
external IR adapters are frontend exports only.
