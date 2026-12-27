# PPX and attribute-driven AST transformations

`<shiba30/frontend_extensions.hpp>` supplies a C++20 SDK, implemented over
the existing native Shiba30 AST/pass ABI, Firestone LibMeta and LibRewrite.
It is not a compiler backend or a text substitution engine. The executable
regressions are in `tests/frontend_extensions.cpp`; a standalone consumer is
`example.cpp`.

## Registration

- `on_node(kind, handler)`: replace a structural AST node, including an ATX
  extension node or a node produced by a profile-specific parser.
- `on_extension(name, handler)`: expand a named envelope. For C23, call
  `register_ppx_envelope(ctx)` to recognize `[%name()]`, `[%name(expr)]`, and
  `[%namespace::name(expr)]`. The optional payload is a real AST ID. Other
  parsers may emit the same `shiba.ppx.extension` AST shape or use `on_node`.
- `on_attribute(style, name, handler)`: use the existing attribute collector;
  standard/GNU/MSVC spelling styles are supported. Handler receives exact
  argument spelling and the owning node.
- `on_meta(name, pass)`: applies a real `firestone::meta::PPXPass` to a quoted
  payload. `ast_builder::quote`, `form` and `lower` bridge structural nodes.
- `on_rewrite(kind, rewriter)`: applies a real `firestone::rewrite::Rewriter`
  over structural terms (each operator is kind and exact text, concatenated
  with `|`; `term_key` constructs it). This is syntax rewriting, not a proof of
  semantic equivalence, and rules must enforce their own side conditions.

Use a registry per native context; `install(ctx)` borrows it and makes it
immutable. The registry must outlive the context. Within a derived profile,
allocate the registry through the profile's `lifetime.make<ppx_registry>()`
in a scoped installer. Install at `SH_DESUGAR` (before semantic analysis) or
`SH_TRANSFORM` for explicitly syntax-only clients. No global mutable handler
registry is created. The engine executes bottom-up and repeats until a fixed
point; attributes execute at most once per owner, occurrence and name during
an invocation. Multiple stages should use different registry instances.
Unknown explicit PPX invocations and malformed expansions fail compilation;
unknown ordinary attributes are left to the underlying frontend. Expansion
errors publish a structured diagnostic with a meaningful logical location;
no physical original-source span is fabricated from preprocessed offsets.

## Builder and hygiene

`capture(id, expected_kind)` enforces a structural match. `add` allocates a
node with the invocation's prepared source span; `make` prepares a replacement
without allocating a root. Captured original child IDs may be moved into a
replacement. If repeated, use `clone` to create a distinct tree: reachable
sharing or cycles are rejected. The original CST remains unchanged;
node IDs outside the tree may remain allocated until context reset.

LibMeta quotation preserves original spans as a designated `@span` form. New
forms without a span inherit the invoking node span. Structural rewrite terms
have no source metadata; generated rewrites are anchored at the invocation.
`fresh` and `scoped_name` preserve an introduced Firestone scope identity by
choosing a distinct valid spelling that cannot collide with any current AST
name or prepared-source substring. Explicit unmarked identifiers are captured
as written. This avoids accidental lexical capture for introduced C-style
names, but does not infer a foreign language's scope/binding rules: its parser,
semantic model and macro handler must honor the identity convention. Expansion
callbacks are trusted local code. They must preserve evaluation count/order
where required, build legal node shapes, and provide appropriate binding
semantics for their language. A copied expression may evaluate twice.

Expansion, rounds, AST allocation, traversal work, recursion and LibRewrite
budgets limit SDK work. Native callbacks themselves are not sandboxed. The
normal frontend pipeline validates transformed ASTs and checks semantics using
the selected model. Shiba30 remains frontend-only.

## Verify semantic hygiene

Fresh spellings prevent incidental lexical collision but do not by themselves
prove preservation of a resolved binding. For a transform that starts with
checked semantics, use `<shiba30/frontend_hygiene.hpp>`:

```cpp
shiba30::frontend::binding_hygiene guard(ctx);
// Transform the tree, declaring any changed identity explicitly:
// guard.replace_identity(old_reference, cloned_reference);
// guard.replace_identity(old_binder, cloned_binder);
// guard.introduce(generated_reference, intended_binder);
// guard.drop_reference(removed_reference);
// Rerun the selected semantic model, then:
guard.verify(ctx);
```

The guard snapshots every published reference-to-declaration identity in the
reachable AST and checks the graph after a semantic rerun. Unexpected
bindings, changed declaration targets, missing surviving identities and
incomplete semantics fail closed. It does not derive language-specific binding
rules; it verifies the facts published by the selected model. Use it within one
translation (e.g. analyze → transform → checked stage), not across reparses or
as a substitute for a language's macro expander. It cannot certify references
that the selected model never publishes.
