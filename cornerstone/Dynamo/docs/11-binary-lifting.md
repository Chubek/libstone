# 11. Bounded binary lifting

`dynamo verify --register-program PATH --lift [PROJECT_DIR]` lifts decoded
`dynamo.register-program.v1` instructions to `dynamo.ssa-program.v1`. The
input follows the existing project contract rules: it must be a JSON document
in `contracts/`, declared by `data_plane.documents` and validated against its
JSON Schema. The register-VM checker runs before lifting.

This is a bounded transformation of the seven explicitly bound register-VM
semantics in [Register VM programs](10-register-vm-programs.md).
Alternatively, `--register-bytecode PATH` decodes the bounded
[DRVM v1 toy format](13-register-bytecode.md) into the same instructions before
checking and lifting. There is no memory, call, native instruction, object,
symbol, relocation or indirect-control-flow ingestion, nor recovery of source structure or types.
`contracts/lifted-facts.json` remains an illustrative, authored fact table.
The register execution extension for fixed cells and internal calls is explicitly
refused with `lift.unsupported`, including nonempty memory or function declarations
that are unused. No memory or interprocedural SSA semantics are inferred.

## Transformation contract

The entry is instruction 0 with all registers unassigned. No parameters are
introduced. Only structurally reachable instructions are emitted. Reachability,
topological ordering, backward live-register analysis and final SSA verification
bind to Firestone; Dynamo supplies the register-to-value translation.

Reachable loops, including entry backedges, are refused with `lift.cycle`.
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
allowance of its total instruction count. An acyclic execution cannot exceed
those allowances. A VM trap (including signed overflow), failure to return,
SSA evaluation failure or unequal i64 return prevents emission. There is no
replacement of a trapping VM execution with a wrapping SSA return.

Success means structural SSA verification and one matching concrete return
from each interpreter. This is a differential check at the single empty input,
not an SMT proof, a theorem about the lifter, or a claim about traps on untaken
paths. Branch outcomes and joins are additionally differentially tested on
fixtures. No solver is invoked and no `proved` verdict is emitted. Loops are
never claimed equivalent.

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
