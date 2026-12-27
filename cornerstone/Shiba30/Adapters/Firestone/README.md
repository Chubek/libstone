# Firestone frontend exports

Include `<shiba30/frontend_ir.hpp>` and link `Shiba30::frontend_ir`. These
adapters preserve the boundary between frontend semantics and compilation.

* `export_ast(context, contract, prepared_filename)` copies a verified
  Shiba AST into an actual `firestone::front::Node` tree using the caller's
  explicit LibFront node contract. It preserves native node IDs, byte spans in
  the prepared source, logical file/line when available, and immutable source
  snapshots. LF1 serialization uses the actual LibFront serializer; the
  exported tree and snapshots own their data.
* `export_firestone(verified_module)` converts the explicitly typed scalar
  MLVM dialect into an actual `firestone::ir::SimpleSSAGraph`, with its
  entry block, constant/arithmetic/compare/select operations, final return,
  and a verifier pass. The caller must first implement a correct source
  language lowering to the scalar dialect; the adapter cannot infer its
  numeric semantics or emit unsupported operations. Unknown dialects,
  missing return and operations following a return fail closed.

The scalar dialect has specific wrapping and signed/trapping semantics.
Because LibIR's graph types are signless and its generic opcode effects do
not represent all those distinctions, the export retains operation names as
annotations, an effect vector per graph instruction, a provenance vector, and
the owning source snapshot. Consumers must preserve these annotations and
consult the effect vectors; arbitrary generic optimizations that ignore trap
effects are not semantics-preserving. Neither adapter performs native code
generation, runtime execution, or whole-program equivalence proof.

See the MLVM adapter README for complete profile-service composition, and
`tests/frontend_ir.cpp` for executable examples.
