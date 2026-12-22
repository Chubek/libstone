# 13 — Tooling, theory packages and IDE

Proposed CLI:
```sh
henpecked check Theory.hen
henpecked build --locked -j 8
henpecked repl
henpecked goals Theory.hen:12
henpecked inspect theorem Arithmetic::add_zero
henpecked export --format hpir-l Arithmetic::add_zero
hencheck --policy no-user-axioms proof.hpc
henpecked explain --theorem Arithmetic::add_zero
henpecked lsp
```

These commands are a design contract, not executable programs provided in the archive.

## Independent checker
hencheck accepts the theory manifest and explicit proof artifact, not proof scripts or arbitrary tactic binaries. Output machine-readable status with kernel/theory identity, checked conclusion, dependencies, limits, diagnostic and elapsed time. Differentiate malformed input from a failed proof and unsupported dialect. Do not return exit zero on Unknown, Limit, Error or incomplete proof. Policy violations should have a distinct status and nonzero exit.

## Build and package system
Use Xtl as the proposed orchestration surface after confirming actual syntax. Theory dependencies are acyclic; compute content-addressed invalidation over canonical sources, imports, kernel version and policy. Build independent theory packages in parallel using read-only snapshots and deterministic theorem IDs. Lock package sources (commit or content hash); never silently follow moving tags. Script and environment access are explicit.
The standard library should start with Pure/HOL basics, Nat, Int, Bool, List, Product, Sum, Option, Set, Map, BitVector and Equational; grow into arithmetic, finite structures, graphs, Hoare and memory models. Do not advertise a library before its theorems check.

## LSP
Provide source diagnostics, hover types, definition/references, goal view, interactive tactic stepping, completion from theorem index, proof dependency graph and incremental checking. Editor cancellation stops tactic work but must not publish incomplete theorem objects. Maintain document revision IDs to avoid stale diagnostics.

### Lab
Build a two-theory dependency DAG with pinned imports, change one exported definition and verify exactly the dependent theory rebuilds; test cycles and untrusted package input.
