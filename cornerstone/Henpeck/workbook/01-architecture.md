# 01 — System architecture

## Product placement

Henpecked lives at cornerstone/Henpecked, rather than the earlier provisional headstone/Lapis path. Keep the product independently buildable. A future reusable firestone/libproof library can house the pure kernel if/when authorized; it must not be a second competing implementation.

Proposed source layout (these are implementation targets, not files claimed to exist):

```text
cornerstone/Henpecked/
  CMakeLists.txt
  include/henpecked/{kernel,hol,dtt,frontend,tactic,certificate}/
  src/{kernel,hol,dtt,frontend,tactic,certificate,driver}/
  theories/{Pure,HOL,Math,BitVector,Memory,Hoare,Temporal}/
  adapters/{smtlib2,wetstone,pcc,dynamo,archml,libsynth}/
  tools/{henpecked,hencheck,hen-lsp}/
  bindings/{c,lua}/
  tests/{kernel,frontend,negative,integration,fuzz}/
  examples/
  workbook/
```

## Boundary table
| Module | Inputs | Outputs | Trusted for theorem admission? |
|---|---|---|---|
| Parser | source bytes | surface AST + spans | No; source fidelity matters |
| Elaborator | AST, imports | typed terms, open goals | No |
| Tactics | goals, context | candidate derivations | No |
| Solvers/LLMs | encoded goals | model, certificate, candidates | No |
| Proof reader | artifact bytes | checked-at-use representation | Decoder is part of checker TCB if unsafe |
| Kernel | well-scoped theory, derivation | opaque theorem or rejection | Yes |
| Exporter | theorem | deterministic artifact | No; recheck on import |
| VM/runtime | extracted code | executable result | Not automatically covered |

TCB includes kernel semantics, invariant enforcement, theorem-bearing environment validation, required parsing/decoding and the implementation platform. FFI code executing in the same process can violate memory safety; untrusted native plugins need process isolation, not just C++ access control.

## The end-to-end loop

1. Read theory declarations, resolve pinned imports.
2. Parse into HIR; elaborate to MIR with explicit metavariables.
3. Generate goals and proof obligations, maintaining immutable snapshots.
4. Tactics construct candidate derivations or report a failure.
5. Lower to explicit LIR with no holes.
6. Kernel checks terms, assumptions, dependencies and inference rules.
7. Store only admitted results; serialize replayable proofs.
8. Load from disk by rechecking under the exact foundation and imported theory hashes.

A theorem is valid *relative to its stated model and assumptions*. Demonstrating a theorem of a model does not itself verify the model against a real compiler or CPU.

### Lab
Sketch a dependency graph where the kernel depends on neither SMTLIB2 nor frontend. Identify the minimum operations that could manufacture a theorem. Confirm no dependency cycle enters the kernel. Deliver an include graph and ABI audit.
