# Scalar backend and scheduling

## MLVM

With `SEQUENTIR_BUILD_MLVM=ON`, `seqir compile mlvm FILE` writes a binary
CCIR artifact for `mlvm verify` and `mlvm run`. The first SequentIR function
is the entry and takes no arguments in this mode. From C++, include
`sequentir/mlvm.hpp` and call `compile_mlvm(program, entry, arguments)` to
choose an entry and embed its arguments. The entry and argument values are
fixed in the resulting artifact. `execute_mlvm(artifact)` executes it in a
fresh MLVM state and returns a u32, with booleans represented as 0 or 1.

The backend lowers directly into MLVM's executable `ccamr.semantic`
dialect. It produces a CCIR artifact with CCAMR's serializer, then imports
and lowers it with the MLVM IR API, which verifies the semantic IR and
bytecode. The MLVM runner lowers the stored artifact to CCAMR bytecode and
executes it. The optional target uses `MLVM::ir` and the CCAMR headers.

| SequentIR input | MLVM lowering |
|---|---|
| Unrestricted `u32` | Nonnegative CCAMR integer; `add`, `sub`, `mul`, and `shl` keep the low 32 bits. Both shifts mask the count with 31. |
| Unrestricted `bool` | CCAMR boolean, including literal, comparison, parameter, branch and return values. |
| `copy`; `add`, `sub`, `mul`, `and`, `or`, `xor`, `shl`, `shr`; `eq`, `ne`, `lt`, `le`, `gt`, `ge` | Register moves and CCAMR scalar instructions. |
| `return`, `jump`, `branch` | CCAMR terminators, with parallel argument copies on the chosen edge. Loops, backedges to the first join, and branches whose arms target the same join are supported. |
| Internal `call` | CCAMR closure call with a fixed argument list and one result. Recursive and mutually recursive calls use the VM's normal frame limits. |

Foreign declarations and calls, affine or linear values, `acquire` and
`release` are diagnosed by the backend. The backend accepts only the
verified v1 scalar program model. Resource consumption and host bindings
belong to other execution paths. MLVM/CCAMR limits apply to generated
registers, instructions, artifacts and execution; they are independent of
the SequentIR reference evaluator's fuel counter.

## Pipeline scheduling

The three-argument `compile(program, target, backend)` uses the default
critical-path list schedule. The overload accepting `PipelineOptions` in
`sequentir/scheduling.hpp` lets callers choose the initial scheduling pass.
The backend can refine the order in its scheduling hook, after which
selection, local slot allocation, and emission run as usual.

`schedule_low_pressure` prioritizes cuts that retire operands.
`schedule_firestone` builds a Firestone scheduling graph for each join and
uses its resource-aware list scheduler. The graph preserves producer-to-use
dependencies and the order of effects. `FirestoneScheduleOptions` controls
issue width, resource capacities, and the occupancy and units needed by
each cut. `Target::latency` supplies dependency delays. The pipeline uses
the verified order of the cut starts; the cycle estimates are not emitted.
