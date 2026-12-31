# MLVM architecture

MLVM organizes implementations by subsystem. A shared catalog provides
stable dispatch IDs and describes their interchange contracts.

| Subsystem | Entry points | Responsibility |
|---|---|---|
| Analysis, runtime and support | `MLVM::mlvm`, C11 subsystem headers, `mlvm_catalog_kernel()` | Language building blocks: analyses, record views, interpretation and runtime operations |
| IR, dialects, syntax and optimization | `MLVM::ilkern`, `MLVM/ir/compiler.h`, `mlvm_ilkern_run()` | Construction, verification, analysis, transformations, lowering and composition |
| Native backend | `MLVM::bekern`, `MLVM/backend/native.h`, `mlvm_bekern_run()` | Instruction selection, allocation, scheduling, layout, encoding and format-specific operations |
| Scripting | `MLVM::scripting`, `MLVM/interop/extens1bl.hpp`, `ilkern.metaprog.script_bridge` | Extens1bl native registry, DSL metaprograms and schema authoring |

The standalone package also exposes separate C ABI entry points for the CCAMR
pipeline (`MLVM::ir`), vector rendering (`MLVM::graphics`), Plaid/CCS
(`MLVM::concurrency`) and bounded bit-vector rewriting (`MLVM::superoptimizer`).
These APIs use opaque handles or `mlvm_k_value` at their boundaries; they do not
export the C++ types of their providers.

`MLVM/ir/scalar.hpp` defines the validated closed scalar SSA block shared by
MuLL and Limestone. Module records and flat scalar syntax convert to the
same typed instructions and SSA operand IDs. Backends accept the types and
operations whose semantics they implement.

The native codegen bridge uses one machine instruction sequence for
`emit_assembly`, `encode_binary`, and `emit_object`. Records have an `opcode`
and optional `operands` array; explicit text lines support directives and
labels. The PGO AMD64 entry point places its CFG and produces this sequence.
Sandstone assembles the shared text to raw bytes or ELF when available. PGO's
failure reports its stage and diagnostic.

`mlvm_k_value` is the C interchange type. Payload and options are borrowed.
Each successful call that returns an envelope gives ownership to the caller,
who must call `mlvm_k_free()`. Check `result.status` before consuming
`result.value`. A null pointer at the call boundary is distinct from an owned
JSON `null` value. The native runners accept names with a `domainlet.` prefix
and default to the first advertised operation when the caller omits one.

ILKERN's `ilkern.compose.pipeline` passes each stage's `result.value` to the
next stage. A stage failure stops the composition and identifies the failed
stage. Use explicit operation names in reusable pipelines so a catalog's
default cannot silently change the intended transformation.

## Sources and adjacent systems

- `.aux/sources-of-truth/langsys` describes the original language-kernel
  contract; `.aux/sources-of-truth/ilkern/DOMIL.md` and the Python declarations
  describe the DOMIL layer. Compare executable behavior, not just signatures,
  before replacing a native adapter.
- `.aux/sources-of-truth/bekern` holds the Python backend reference; the
  standalone native catalog takes its entries from `backend/catalog.json`.
  `.aux/sources-of-truth/infobank` is architecture evidence, with separate
  provenance and coverage requirements described in [TARGETS.md](TARGETS.md).
- The CCAMR artifact pipeline uses the compiler and bytecode VM in
  `headstone/CCAMR`. `tourchstone/extens1bl` supplies source script evaluation,
  metaprogramming, and dialect authoring. The SMT library is `headstone/SMTLIB2`,
  and Plaid is in `moonstone/plaid`.
- The public Sandstone interfaces are in `sandstone/include`. Limestone's
  current VMWeave source is in `limestone/vmweave`. Firestone LibDSL is in
  `firestone/libdsl`. These locations identify candidate providers; see
  [COMPLETION.md](COMPLETION.md) for what MLVM actually reaches.
