# IL

The IL representation and passes live in `src/il/`, lowering in
`src/compiler/lower.c`, and execution in `src/vm/`. The public compile,
execute, and dump APIs are declared in `include/xtl.h`.

## Instruction set

Three-address code over Tcl values with single-static-definition temps
(`t0..`, enforced by the verifier). Operand ownership is the runtime's:
temps own one refcount each; the store shares.

| Op | Form | Meaning |
|---|---|---|
| `const` | `tD = const literal` | fresh string value (no substitution) |
| `loadvar` | `tD = loadvar name` | variable read (error when missing) |
| `storevar` | `storevar name, tS` | variable write; result value is `tS` |
| `add/sub/mul/div/mod/and/or/xor` | `tD = op tA, tB` | arithmetic and bitwise operators (`expr` core) |
| `call` | `[tD =] call "head", "w1", ... [vN]` | runtime dispatch with guard |
| `jump/jump_if_false` | `jump target`, `jump_if_false tS, target` | unconditional or conditional transfer |
| `ret` | `ret tS` | procedure/script return (code RETURN) |
| `done` | `done` | unit end |

`call` replays the parsed command through the same per-command evaluator
as the tree-walk (`Xtl_EvalOneCommand`), so substitution, dynamic
dispatch, completion codes, and `errorInfo` handling are identical by
construction. It records the command version seen at lower time (`[vN]`,
empty head = dynamic dispatch, no guard).

## Lowering

`Xtl_LowerScript` specializes an isolated, braced `expr` with supported
literals, variable references, and `+`, `-`, `*`, `/`, `%`, `&`, `|`, `^`. The evaluator preserves Tcl numeric semantics, including floor division and divisor-signed remainder. Other commands use
captured calls. Inlined expressions still use the standard arithmetic and
variable operations whenever they leave the native trace.

## Verification, printing, rewriting

`Xtl_ILVerify` checks opcode and branch targets, temp definitions and uses,
required operands, and the `done` terminator. `Xtl_ILPrint` dumps one
instruction per line with source locations (`ildump`, `Xtl_DumpUnit`).
`Xtl_ILFoldConsts` folds operations with known integer operands when the
result fits; unused constants from straight-line units can then be removed.

## Execution and guards

`Xtl_ExecUnit` verifies, checks staleness, and runs the VM.
`Xtl_EvalIL` is the one-shot parse→lower→verify→execute path,
equivalent to `Xtl_Eval` (see `tests/test_il.c` equivalence battery and
`tests/test_differential.c` against Tcl 9). `Xtl_CompileProc` +
`Xtl_ExecProcUnit` compile and run a proc body with frame discipline —
the hook a metatracing JIT specializes.

Every unit records the global guard epoch, the variable epoch, and per-call
command versions (see below). `Xtl_UnitIsStale` reports drift; stale
units fail closed (recompile), never silently wrong.

## Sandstone tracing JIT

`XTL_USE_JIT=ON` (default) enables the native trace tier on Linux x86-64.
The VM counts visits within retained IL units and compiles hot runs of integer
operations and observed branch paths using Sandstone's SandSLAB and x86 ISA.
Native code keeps intermediate integers in a private buffer. On overflow,
unsupported values, or a different branch outcome, execution resumes in the
VM at the appropriate instruction. Division, remainder, variable accesses and Tcl calls remain VM
operations. Unit ownership also controls the lifetime of the executable
mappings. `-DXTL_USE_JIT=OFF` uses the portable VM throughout.

On this native tier, `XTL_USE_DYNAMO=ON` (default) consults Dynamo's
normalizer for `x + 0`, `x - 0`, and `x * 1` when the right operand is a
constant produced within the trace. These particular identities also hold
for Tcl's arbitrary-precision integers and cannot overflow a native `long`.
The left operand still has its ordinary integer guard and side exit; result
materialization and VM fallback are unchanged. Other Dynamo bit-vector
rewrites are not applied to Tcl arithmetic. Set `-DXTL_USE_DYNAMO=OFF` to
build the same trace tier without these rewrites. No general speedup is
guaranteed; the pass only removes native instructions for matching traces.

## Guard epochs and command profiling (`src/runtime/jit_support.c`)

- `Xtl_GuardEpoch`: bumped on every command (re)definition, deletion,
  and rename. `Xtl_CommandVersion(name)`: per-command version (1 at
  first definition, 0 when unknown).
- `Xtl_VarEpoch`: bumped on writes landing in the global namespace
  (conservative: `errorInfo`/`errorCode` writes move it too).
- `Xtl_ProfileEnable/Reset/Count`: per-command execution counts, enabled
  without semantic effects. `Xtl_ProfileHotCallback`: fires once when a
  count reaches the threshold (must not evaluate reentrantly).
- `Xtl_TraceVarC/UntraceVarC`: C callbacks on variable write/unset
  (`"wu"` ops; `"read"` is rejected — read tracing is not implemented).
- The `trace` command supports `read`, `write`, `unset`, and `array` variable
  operations: `trace add/remove variable name ops proc`,
  `trace info variable name`. `rename old new` re-links a command in its
  namespace (empty new deletes), moving versions and the epoch.

## Standalone arithmetic AOT

```sh
xtl-aot -e '($x & 7) | ($y ^ 2)' -o program.c
cc -std=c17 program.c -o program
./program -5 16
```

The standalone output handles checked signed-long addition, subtraction,
multiplication, floor division, divisor-signed remainder and bitwise
AND/OR/XOR. Zero divisors, noncanonical command-line integers and native
overflow fail explicitly with status 3. It does not silently truncate Tcl
bignums; arbitrary Tcl programs still need the evaluator.

## General script AOT and hot procedures

`xtl-aot --script program.tcl -o program.c` emits parsed command data
and straight-line native C command dispatch. The generated program links
to Xtl; dynamic code, substitutions and commands continue using the
runtime. This is separate from the standalone arithmetic output above.

The opt-in `xtl::jit enable ?threshold?` command enables the Linux x86-64
native procedure tier, including general prepared command sequences and
the existing arithmetic specialization. See [extended runtime and tooling](phase4-completion.md)
for invocation, scope and limitations.
