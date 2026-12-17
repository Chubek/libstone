# MLVM architecture

MLVM has three kernel families behind a shared catalog. A catalog entry names
an operation and describes its interchange contract. The entry's presence
does not establish that the advertised semantics are executable.

| Layer | Entry points | Responsibility |
|---|---|---|
| LANGSYS | `MLVM::mlvm`, C11 subsystem headers, `mlvm_catalog_kernel()` | Language building blocks: analysis, transformations, interpretation and runtime operations |
| ILKERN | `MLVM::ilkern`, `mlvm_ilkern_run()` | IR construction, verification, analysis, transformations, lowering and composition |
| BEKERN | `MLVM::bekern`, `mlvm_bekern_run()` | Instruction selection, allocation, scheduling, layout, encoding and format-specific operations |

The standalone package also exposes separate C ABI entry points for the CCAMR
pipeline (`MLVM::ir`), vector rendering (`MLVM::graphics`), Plaid/CCS
(`MLVM::concurrency`) and bounded bit-vector rewriting (`MLVM::superoptimizer`).
These APIs use opaque handles or `mlvm_k_value` at their boundaries; they do not
export the C++ types of their providers.

The PGO API in `MLVM::ilkern` uses the named ILKERN CFG record. Profile
collection, merge and placement use that record directly. The AMD64 compilation
entry point runs placement first, lowers the chosen layout, then calls the
existing ILKERN-to-BEKERN object-emission bridge. On failure it returns the
failing stage and its diagnostic. This pipeline does not accept CCAMR artifacts
as input.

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
  standalone native catalog takes its BEKERN entries from `bekern/catalog.json`.
  `.aux/sources-of-truth/infobank` is architecture evidence, with separate
  provenance and coverage requirements described in [TARGETS.md](TARGETS.md).
- The adjacent frontend is `headstone/CCAMR`, the SMT library is
  `headstone/SMTLIB2`, the Tcl-family project interpreter is `headstone/Xtl`,
  and Plaid is in `moonstone/plaid`.
- The public Sandstone interfaces are in `sandstone/include`. Limestone's
  current VMWeave source is in `limestone/vmweave`. Firestone LibDSL is in
  `firestone/libdsl`. These locations identify candidate providers; see
  [COMPLETION.md](COMPLETION.md) for what MLVM actually reaches.
