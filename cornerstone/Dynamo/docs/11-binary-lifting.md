# 11. Bounded binary lifting

`dynamo verify --register-program PATH --lift [PROJECT_DIR]` lifts decoded
`dynamo.register-program.v1` instructions to `dynamo.ssa-program.v1`. The
input follows the existing project contract rules: it must be a JSON document
in `contracts/`, declared by `data_plane.documents` and validated against its
JSON Schema. The register-VM checker runs before lifting.

This is a bounded transformation of the explicitly bound register-VM
semantics in [Register VM programs](10-register-vm-programs.md).
Alternatively, `--register-bytecode PATH` decodes the bounded
[DRVM v1 toy format](13-register-bytecode.md) into the same instructions before
checking and lifting. This CLI does not ingest native code or object files,
resolve indirect control flow, or recover source structure or types.
`contracts/lifted-facts.json` remains an illustrative, authored fact table.
Fixed initialized cells are lowered to SSA values; calls and function
declarations are refused with `lift.unsupported`. Call instructions are reported
at their original source index.

## Transformation contract

The entry is instruction 0 with all registers unassigned. No parameters are
introduced. Only structurally reachable instructions are emitted. Reachability,
topological ordering, backward live-register analysis and final SSA verification
bind to Firestone; Dynamo supplies the register-to-value translation.

A loop header can take values from a backedge. Cyclic graphs use Firestone's
forward kind and backward liveness solvers before assigning phis. Entry
backedges and cyclic programs that do not return within the execution budget
are refused with `lift.cycle`.
Acyclic control flow may have multiple returns and may visit instructions in
an order different from their numeric indices. Blocks start at the entry,
branch destinations and reachable instructions following control transfers.
The output lists blocks in ascending source-index order, with IDs `bINDEX`.
Definitions use `vINDEX`; join phis use `pINDEXrREGISTER`. Renaming reads all
source operands before changing the destination binding, including when a
register is both a source and destination.

At each join, a register live on entry gets a phi when predecessor definitions
differ, with exactly one input per distinct predecessor. Identical definitions
are shared. Dead registers require no phi. Phi inputs are ordered by ascending
predecessor source index, independently of topological processing order.
`i64.const`, `i64.add.checked`, `i64.sub.checked`, `eq`, `jump`, `branch` and
`i64.return` map to SSA `const`, `add`, `sub`, `eq`, `jump`, `branch` and `ret`.
Fixed cells (`i64.cell.load`, `i64.cell.store`) are private to the checked
program. A live initial cell gets an entry `const`; each load and store becomes
a `copy`. Values for the same cell merge at joins just as registers do.
The lift preserves the effect of writes on later reads; it exposes no final
memory or external address space.
Integer values have type `i64`, Boolean values `i1`. A branch with identical
targets becomes a jump after its Boolean source has been checked.

The VM permits dynamic register kinds; this lift requires consistent kinds
at each live join and correctly typed uses on every structurally reachable
path, including infeasible branches. Incompatible kinds are explicitly refused
with `lift.type`. Reusing a dead register for a different kind is supported.
The output must satisfy `verify_ssa_program`, including its limits of 256
blocks and 4096 instructions (phis and inserted jumps count). Resource limits
produce a refusal, never a partial program.

## Semantic evidence and overflow

VM arithmetic is checked signed i64 arithmetic, while SSA arithmetic wraps.
Consequently every lift also runs the checked VM with an instruction allowance
of the input length, then evaluates the verified SSA with no inputs and an
allowance of its total instruction count when the graph is acyclic. A cyclic
graph uses a separate allowance of 100,000 instructions per interpreter.
A VM trap (including signed overflow), failure to return,
SSA evaluation failure or unequal i64 return prevents emission. There is no
replacement of a trapping VM execution with a wrapping SSA return.

Success means structural SSA verification and one matching concrete return
from each interpreter. This is a differential check at the single empty input,
not an SMT proof, a theorem about the lifter, or a claim about traps on untaken
paths. Branch outcomes and joins are additionally differentially tested on
fixtures. No solver is invoked and no `proved` verdict is emitted.

## CLI output

On success stdout is the SSA document itself, with the original IR name and
no wrapper or extra fields. The host checks it using a graphical view of that
name; it does not change the project's register-VM declarations. A graphical
project/model with that name can consume the result using the existing SSA
schema and verifier. `--lift` is mutually exclusive with `--against` and
`--rewrite`, and requires `--register-program` or `--register-bytecode`.

With `--steps COUNT`, stdout still contains the SSA document. After lifting,
the input VM program is executed with that explicit budget. Its existing
`register-program` execution report is written as JSON to stderr. Exhaustion
or a trap exits nonzero; the lift's differential check uses its own sufficient
allowances, independently of `COUNT`. Without `--steps`, successful lifting
writes nothing to stderr.

A failed lift exits nonzero with no stdout document and a structured stderr
report: `kind: "register-lift"`, `name`, `status` (`invalid` for rejected VM
input or `refused` for unsupported lifting), `diagnostics` (code, message and
optional source instruction index), and `ssa_diagnostics` (existing SSA
locations). Schema/parser/usage failures retain the driver's existing errors.
This operational report introduces no persisted data-plane document format.

From example 04:

```sh
dynamo verify --register-program contracts/register-program.json --lift
dynamo verify --register-program contracts/register-program.json --lift --steps 6
```

## C++ API

`<dynamo/register_vm_lift.hpp>` declares
`lift_register_vm_program(register_model, program, ssa_model)`. The caller
supplies the existing register model and a graphical target model; the output
`ir` is the target model's name. `RegisterVmLiftResult` contains a status,
optional `SsaProgram`, VM/source diagnostics, SSA diagnostics and the concrete
`checked_return`. Only `lifted` contains a program and checked return.
The API checks the source, verifies the output against the supplied target,
and performs the same concrete differential check as the CLI. It reuses
`SsaProgram` and the existing VM and SSA evaluators.

## Linux x86-64 SysV object round trip (C++)

`<dynamo/native_x86_64.hpp>` provides `emit_assembly`, `lift_elf`, and
`validate_elf` for target profile `dynamo.linux-x86-64-sysv-register-vm/v1`.
It compiles a checked register VM with a closed `int64_t entry(void)`
signature. The supported instructions are constants, checked add/subtract,
equality, branches/jumps, direct calls to declared zero-argument functions,
and returns. VM registers use disjoint 8-byte stack slots, with a 16-byte
aligned frame at calls. RBP is saved, RAX and RCX are scratch, and stack
control is limited to the fixed prologue, `leave`, and `ret`. Arithmetic
overflow edges use `ud2`; emission requires the VM to return under its
declared call-depth limit and a 100,000-instruction budget. Fixed cells,
external calls, and general SysV signatures are outside this backend.

Assemble the returned AT&T text with a GNU-compatible assembler and link the
object with the system compiler driver (`cc -no-pie` for an executable this
profile can reopen). Objchain's `inspect_elf.h` reads the object or executable
from memory; the independent instruction reader accepts only the profile's
exact x86 instruction forms. It locates non-overlapping sized function symbols
and resolves direct edges; local branches must land at decoded instruction
boundaries. Supported object relocations are direct `R_X86_64_PC32` and
`R_X86_64_PLT32` calls with
RELA addend −4 to a defined function in the selected module. Linked functions
must map to executable, non-writable load segments. The reader accepts
little-endian ELF64 x86-64 `ET_REL` and `ET_EXEC`, up to 16 MiB, and rejects
unknown encodings, unused relocations inside selected bodies, and malformed
or ambiguous selected symbols. It does not load or execute arbitrary inputs.

`validate_elf` checks the decoded operations, register slots, edges, and
callee names against the original VM, then checks the corresponding bounded
execution with Firestone. The profile's test additionally calls the actual
linked symbol on the CPU. These checks do not authorize a strict pipeline
stage or imply full-machine, whole-program, or general ELF equivalence.
