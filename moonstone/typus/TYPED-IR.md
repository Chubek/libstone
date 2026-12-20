# Checked-expression TypedIR

`typus typed-ir BOOK EXPRESSION [--expected TYPE]` emits version 1 JSON.
It contains one checked expression, its type, module, book path, node
annotations, and evidence. Expressions and types use the same nested
array/atom encoding as `typus emit`.

Without `--expected`, Typus infers the type. With it, Typus checks the
expression against that type.

## Node annotations

`nodes` contains `{ "id": "...", "type": ... }` entries in tree order. The
root ID is `0`; following each dot-separated zero-based array index after
the root locates the node in `expression`. For example, `1 + 1` has three
`Int` nodes: `0`, `0.1`, and `0.2`. The two uses of `1` are distinct
occurrences. IDs are stable for the same parsed tree, including when the
kernel generates different internal binder names. Edits that change the
tree can change its paths.

Annotations include function heads, arguments, binder domains and bodies,
and elaborated terms such as Peano numerals. Binder names and syntax markers
such as the `+` above are not term nodes. The type is the kernel's inferred
or contextually checked type; for example, a pair may receive its type from
the function taking it as an argument. Annotations need not be fully
normalized. In annotation types, `$local:<id>` references the binder at that
expression node. `$bound:<depth>` names a binder internal to the annotation
type; `$dict:<depth>` marks an instance requirement. Depth starts at zero
within each annotation type. The IR covers one expression and has no source
spans.

## Evidence and replay

`typus-kernel` evidence records a successful Typus check. The replay inputs
are the original expression and optional expected type. In Python, with
`moonstone/typus` on the module search path, call
`typed_ir.replay(book, artifact)` with the decoded JSON and a book you trust.
The CLI equivalent is `typus replay-ir BOOK ARTIFACT.json`, with `-` for stdin.
Replay loads that book and its imports, rechecks the judgment, and compares
the resulting syntax, type, evidence, and node annotations. It returns `True`
on success and raises on rejection. The artifact's `source` path is
informational: replay uses the book supplied by the caller. Kernel replay
still trusts Typus's checker and the declarations in that book.

For an expected refinement, `--headstone PATH` selects a Headstone SMTLIB2
shared library, or `--solver COMMAND --solver-arg=ARG` selects an SMT-LIB
subprocess (repeat `--solver-arg` for additional arguments).
The kernel checks the base type (recorded at node `0`) and the solver reports
on the instantiated predicate without assumptions. Only a small Bool/Int
expression subset is supported; unsupported expressions and `unknown`,
errors, or satisfiable obligations fail. Evidence marked `smt` records the
solver result as solver-trusted.

When available, `evidence.certificate` separately records a `bool-affine-v1`
proof of the translated predicate. Its rules cover literal truth, reflexive
Boolean equality, conjunctions of proved terms, disjunctions with a proved
branch, and integer comparisons where all variable coefficients cancel.
Replay re-derives the predicate from the supplied book and checks the proof
without running or trusting a solver. A solver result without a certificate
cannot be replayed. Neither kind of SMT evidence is a Typus proof term.
See [SMT.md](SMT.md).

`typus typemap BOOK [--target TARGET]` emits the name-indexed declaration
map and optional scalar ABI mappings described in [TYPEMAP.md](TYPEMAP.md).
The Python SDK provides `typed_ir()`, `replay_ir()`, and `typemap()` methods.
