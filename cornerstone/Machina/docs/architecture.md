# Architecture and correctness

## Compilation pipeline

1. Lex and parse the three independent specifications.
2. Resolve and validate the structured semantic IR: immutable local IDs,
   typed operand categories, stack effects, terminal paths and jump edges.
3. Build a grammar-directed AST; use its named productions in explicit
   lowering rules.
4. Emit opcodes and operands; resolve scoped label fixups.
5. Verify the bytecode graph using a worklist over exact stack heights.
6. Execute via interpreter or generate a specialized native translation.

The machine fingerprint includes names, capacities, instructions, operand
kinds, declared effects and transition bodies. Fuel and native policy are
not part of the machine's instruction semantics.

## IR and state

The C++ SDK exposes the semantic IR as Expr and Statement trees with resolved
local IDs. Control-flow metadata (fallthrough, halt, trap, target operand
indices and peak stack growth) is derived rather than duplicated in the DSL.
It is a structured, word-typed effect IR rather than a full SSA compiler IR.
The interpreter explicitly sequences expression effects. Native code generation
emits C++ temporaries to preserve the same left-to-right order.

The native entry point is `extern "C" void machina_entry(State*, Word fuel)`.
The host owns storage and passes a data-only state struct; native code does
not allocate a second VM. The same runtime helpers check stack/memory
accesses, arithmetic corner cases, and transition effects in both tiers.

## Native compilation

The native backend specializes every bytecode occurrence with constant opcode
operands, and emits direct control-flow edges to known destination labels.
No opcode decoder or interpreter function is called by generated transitions.
Every native label performs the same status, fuel and PC checks as the reference
engine. Soft faults are caught inside the shared object's entry point, so no
C++ exceptions cross that entry point.

The baseline compiler invokes a host C++ compiler with -O0, while the optimized
tier uses -O2. `posix_spawnp` launches the compiler without a shell, with
outputs in a private `mkdtemp` directory; the host
loads the generated shared object through dlopen/dlsym. Files and mappings are
released by RAII. Compiler diagnostics are propagated on failure. Native
compilation is deliberately limited to 20,000 instructions per module.

During tier changes, state already exists in the common ABI. At instruction
boundaries it can resume through another executable engine without reconstructing
state; this is boundary-level on-stack replacement, not speculative frame
deoptimization. The generated native code specializes the whole bytecode
image, not hot traces. A native module may be re-used for multiple compatible
fresh runtimes through the C++ SDK; it must not be used with an unrelated
bytecode image's state.

## Verification

The verifier checks opcode validity, operand count/kind, slot and jump bounds,
fallthrough bounds, stack underflow, transient overflow and equal-height joins.
It checks all instruction encodings even if unreachable and propagates heights
from the actual entry. Machine transition validation checks local uses, recognized
primitives, effect accounting and structured control termination.

This verifies a limited safety property, not total functional correctness:
program termination, source-language correctness, equivalence of arbitrary
machine specs, and freedom from deliberate runtime traps are not guaranteed.

## Instrumentation and tests

The reference interpreter exposes a C++ observer hook called per instruction
after the step counter increments and before state transformation. The CLI
profile reports opcode counts and adjacent dynamic instruction pairs.
The CLI differential command compares status, error, PC, steps, result, stack
and memory including slots, across reference, baseline and optimized
execution. The tests additionally exercise mid-program tier changes,
budget exhaustion/resume, boundary arithmetic and a seeded arithmetic sequence.

## Native safety boundary

Bytecode verification and checked memory keep normal machine operations
inside VM stores, but this application does not promise a sandbox for
untrusted input. Specifications can induce expensive parsing and JIT
compilation, choose memory capacities, or run until fuel is exhausted.
The host compiler and generated code execute with the host's permissions.
The C++ SDK's public structures must be treated as trusted: do not mutate a
validated Machine/Program/State into an inconsistent shape. Use OS isolation
if exposing this system to untrusted clients.
