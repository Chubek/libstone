# Scope, limitations and future extensions

Machina provides an end-to-end implementation of its **explicit transition**
model: grammar + lowering + word-state machine to checked bytecode and native
JIT. It is not a complete implementation of every research technique originally
proposed for the broader Machina system.

| Original direction | Current status |
|---|---|
| Grammar and AST | Implemented with token-level PEG and named tree nodes; ASDL import absent |
| State semantics | Implemented as typed word-state transitions with bounded stack, slots and memory |
| Instruction set | Explicit declarations; derived control/effect metadata; no automatic ISA search |
| Lowering | Explicit named AST lowering, not grammar-only compiler inference |
| Reference interpreter | Implemented |
| Threaded interpreter | Not implemented |
| Baseline native JIT | Implemented through specialized C++ and host compiler, not copy-and-patch |
| Optimizing native JIT | Implemented through host compiler -O2, not a Machina SSA optimizer |
| Meta-tracing JIT | Not implemented |
| Superinstruction discovery | Profiling counts pairs; automatic fusion is not implemented |
| OSR | Resumable instruction-boundary tier transitions; speculative deoptimization absent |
| Type system | One 64-bit word representation and operand categories; no high-level type inference |
| State structures | Stack/register/word-memory models; managed objects, graph reduction and closures not built in |
| Runtime | Checked bounded storage and fuel; GC, FFI-to-guest, exceptions and concurrency absent |
| Native targets | Whatever host architecture a compatible C++ toolchain and POSIX loader support; tested only Linux x86-64 |
| SDK | Static/shared C++ and C APIs, no dynamic plugin framework |
| Verification | Structural transition/bytecode checks and differential tests; not an SMT proof of equivalence |
| Libstone integration | Standalone; no external repository or dependencies assumed |

Next sensible milestones:

1. Extend SEIR with explicitly typed SSA, rich memory regions and modeled calls.
2. Add verified superinstruction formation that preserves instruction-level
   trap and budget observations; current profiler provides frequency data.
3. Add template-based machine-code generation with W^X executable storage and
   architecture-specific relocation tests.
4. Add speculative guards, stack maps and deoptimization recipes.
5. Implement alternative semantic formalisms, automatic instruction-set
   discovery and compiler derivation as separate synthesis modules.
6. Integrate Libstone components after inspecting and verifying their real APIs.

No cross-platform, performance, sandboxing or exhaustive correctness claims
are made. Test coverage is documented in the package's test record.
