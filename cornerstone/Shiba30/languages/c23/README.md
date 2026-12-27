# C23 reference language profile

[`profile.yaml`](profile.yaml) defines the shipped `c23` profile and derives
from `ShibaCore`. `standard_registry()` (`<shiba30/frontend_manifest.hpp>`,
linked with `Shiba30::frontend`) loads the manifest when the native C23
capability is available. The bindings select Shiba30's native preprocessor,
lexer/parser, AST representation, and semantic stages.

`core_registry()` from `<shiba30/frontend.hpp>` still supplies the equivalent
profile through the header-only SDK compatibility path.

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

The default is parse-only. Set `options.semantic` to `true` for the native
constraint checks, or derive a checked profile by setting
`profile.semantic_default = true`. The semantic model depends on `c23.parser`;
the binding/types, control, constants, and flow stages in turn depend on that
model. A non-C frontend can derive directly from `ShibaCore`.

[`example.cpp`](example.cpp) exercises `#elifdef` and `__STDC_VERSION__` during
preprocessing and `static_assert` in a checked derivative (C23 draft N3220,
§§6.10.2, 6.10.10.2, and 6.7.12 in the repository's `C23.txt`).
`SH_SEMANTIC_CHECKED` means the model completed its implemented checks.
ABI-dependent layout, variadic/function compatibility, cross-unit linkage,
and constant-expression rules are only partially modeled; see
[`FRONTEND-SERVICES.md`](../../FRONTEND-SERVICES.md) for details. Shiba30
exports frontend results such as AST, diagnostics, and optional IR. It
doesn't provide a C runtime, a linker, or native code generation.
