# Scheme reference frontend

This profile demonstrates a non-C, dynamically typed frontend built using
Shiba30's public language, tree, semantic, diagnostic, repair, and graph
interfaces. It does not interpret or compile Scheme to native code.

```cpp
#include <shiba30/scheme.hpp>

auto *ctx = sh_new();
if (shiba30::frontend::install_scheme(ctx)) {
    sh_options options{};
    options.target = "ast";
    options.format = "json";
    options.sink = "memory";
    options.no_preprocess = 1;
    options.no_scripts = 1;
    const char input[] = "(let ((x 10)) (+ x 1))";
    int accepted = sh_compile(ctx, input, sizeof(input)-1, "example.scm", &options);
    // Inspect AST/CST, semantic facts and diagnostics using the usual API.
    (void)accepted;
}
sh_free(ctx);
```

The reference profile supports:

- Parenthesized forms, line comments and nested block comments, case-sensitive
  ASCII identifiers, UTF-8 strings and Unicode character literals, decimal
  integers/rationals/reals, Booleans.
- Quoted proper and improper lists, symbols, and vectors, including shorthand
  quote. Quoted data is distinct from expression and identifier AST nodes.
- Variable and procedure definitions, fixed and rest lambda parameters,
  internal definitions before expressions, assignment, conditional, begin,
  and/or, basic cond clauses, let, let*, letrec, letrec*, and named let.
- Lexical reference-to-declaration edges, duplicate binder checks, assignment
  checks, scoped visible names, implicit primitive bindings, dynamic type facts
  for literals and known primitive result categories, and advisory diagnostics
  for direct arity/non-procedure errors.
- Structured byte-span diagnostics and guarded, possibly incorrect identifier
  repairs when a unique close visible spelling exists. Missing closing
  parentheses also yield suggested edits. Repair preview validation uses a
  fresh reference profile context; passing its check does not prove program
  intent or runtime correctness.
- A lossless CST and separate structural AST with namespaced node kinds.
  The graph target emits structural edges and lexical declaration edges,
  not a target-machine IR or inferred control-flow graph.

The installer registers one profile on a fresh context. Component functions
`register_scheme_parser`, `register_scheme_contracts`,
`register_scheme_semantics`, and `register_scheme_ir` may instead be
used individually by SDK clients composing their own profile.

## Scope

This is a bounded Scheme subset, not an R7RS implementation. It assumes
a finite, implicitly imported primitive environment rather than the Scheme
library system; rejects duplicate top-level bindings, treats imported
primitives as immutable, and reports unbound lexical names as errors.
It does not evaluate expressions, enforce letrec initialization-time
restrictions, prove dynamic types, expand macros, implement syntax-rules,
process imports/libraries, or implement continuations, runtime storage,
or the standard library. The primitive table supplies frontend facts
only. The reader rejects unsupported numeric radices, complex/special
numbers, datum comments, datum labels/cycles, bytevectors, quasiquote,
escaped identifiers and reader directives. Unsupported reserved special
forms and unsupported cond => clauses are rejected rather than
masquerading as applications.

Input is limited to 4 MiB, 200000 tokens, nesting depth 128, and
4096-byte symbol/numeric spellings; only the first 256 distinct visible
names are published, and semantic completeness is marked incomplete
when that publication limit is exceeded. Always use raw preparation so
diagnostic positions agree with the input bytes. Shiba30's default
C preprocessor is not a Scheme reader.
