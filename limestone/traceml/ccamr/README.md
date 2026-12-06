# A CCAMR interpreter frontend for TraceML

This frontend parses CCAMR's existing AST and directives. The entry is an
**interpreter function**, not the guest program. CCAMR lowers the interpreter
to an owning CESK-Theta tape; the existing CESK runtime records and replays
its hot paths. No Lua evaluation, dynamic library load, or native execution
is done while lowering. Existing TraceML and CCAMR entry points are unchanged.

## Try it

From libstone's root:

    cmake -S limestone -B build/limestone -DLIMESTONE_BUILD_TOOLS=ON \
      -DLIMESTONE_BUILD_TESTS=ON -DLIMESTONE_ENABLE_PERSISTENT_CACHE=OFF \
      -DLIMESTONE_ENABLE_NATIVE_FFI=OFF
    cmake --build build/limestone --target traceml-ccamr traceml-ccamr-test
    ctest --test-dir build/limestone -R '^traceml-ccamr-' --output-on-failure

    demo=limestone/traceml/ccamr/counter-vm.lua
    build/limestone/traceml-ccamr "$demo" dispatch \
      --green program=2 --red remaining=8 --red acc=0 --blue bias=0 \
      --hot 1 --dump dispatch.cesk --trace-ir

The fixture implements a two-operation countdown VM. Its bytecode word
selects a scale, used to dispatch Add3 or Double at each tick. The JIT
records the repeated Add3 path. On the final tick, the guard side-exits
**before** the branch, and the interpreter dispatches Double exactly
once. Both traced and interpreted runs return 42. Add `--native` to try
the existing native AMD64 segments; check `native_entries` rather than
assuming every operation was compiled. Use `--hot 0` for interpretation.
`--compile-only` writes the listing without running and needs no red
inputs. The listing is diagnostic CESK notation, not a reload format.
C++ callers get the verified tape directly in memory.

## Roles and stages

Put directives before the target function. Every formal has exactly one
stage. For example:

    {!Trace#dispatch}
    {!TraceGreen#dispatch:(program)}
    {!TraceRed#dispatch:(remaining, acc)}
    {!TraceBlue#dispatch:(bias)}

- **Green** is a read-only interpreter/tracer specialization input (for
  example a guest bytecode word). Lowering embeds its exact value. Using a
  different green value means creating another tape, so it cannot reuse a
  trace guarded for an incompatible green specialization. This first
  implementation specializes once per invocation of the frontend; it does
  not maintain a persistent profile or a PyPy-style dynamic green tuple
  table.
- **Red** is live VM state. Red formals and VM locals are lexical CESK
  store cells. One tape can be run with different red inputs.
- **Blue** is a frontend-only metaprogram input, not a PyPy color.
  `ltrace.stage(expr)` evaluates a pure scalar expression over literals and
  blue inputs once, emits its value, and does not allocate a blue VM slot.
  Blue inputs cannot be read in ordinary runtime expressions or from a
  dynamic VM scope. Nested runtime specialization and arbitrary build-time
  execution are deliberately out of scope.

The supported dialect has wrapping signed 64-bit Lua integer arithmetic
(`+`, `-`, `*`, unary `-`, `&`, `~`, `|`), booleans, comparisons, lexical
scalar locals, single assignment with a fixed type, `do`, `if`/`elseif`,
boolean `and`/`or`, `while`, `break`, and scalar `return`. Parameters
currently accept integer values; intermediate locals and results can
also be booleans. Conditions must be boolean. For example, `not 0` is
false, as in Lua, rather than borrowing CESK's integer truthiness.
Floats, floats produced by `/`, floor division, remainder, Lua shifts,
tables, closures, ordinary calls, implicit globals, multiple results and
arbitrary effects are rejected rather than translated with different
semantics. Fixed lexical cells are allocated in the entry prologue, not
on every loop iteration. Default execution limits still apply.

## ltrace

The CCAMR source intrinsics are recognized during lowering:

- `ltrace.merge()` as the first statement of a `while` body marks the
  condition PC as the eligible on-stack replacement (OSR) entry. Ordinary
  loops remain interpreted. Backward arrivals heat the marked entry; OSR
  uses the live CESK state. The intrinsic emits no guest operation.
- `ltrace.guard(bool_expr)` as an entire `if`/`elseif`/`while` condition
  names a branch for source diagnostics and lowers to `Test` + `Branch`.
  It is not an assertion. Either condition outcome is valid; a mismatched
  recorded outcome deoptimizes before the branch. Ordinary dynamic
  branches in a trace also retain their guards.
- `ltrace.stage(expr)` crosses the blue-to-runtime stage boundary.
- `ltrace.load(name)` and `ltrace.store(name, expr)` access a lexical VM
  cell, not a native address. Store checks lexical mutability and type.
- `ltrace.op("Add", a, b)` names a supported CESK ISA operation directly:
  `Add`, `Sub`, `Mul`, `BitAnd`, `BitOr`, `BitXor`, `Eq`, `Ne`, `Lt`, `Le`,
  `Gt` and `Ge`. It does not expose unchecked addresses, labels, or host
  memory; control transfer still comes from source-level control flow.

For embedding, link the build-tree CMake target `traceml_ccamr`, include
`frontend.hpp` and `ltrace.hpp`, and use the namespaces
`limestone::traceml::ccamr_frontend` and `limestone::traceml::ltrace`.
`lower` produces tape, source positions and role/guard/merge metadata;
`execute` takes only red bindings. `ltrace::analyze` summarizes tape
operations and backedges; `validate` checks ISA operands, lexical layout,
allocation prologue and operand-stack heights at control-flow joins.
`structured` lifts a recorded CESK path into the existing structured trace
IR, and `rewrite` verifies and optimizes a copy. Those are inspection and
transformation operations: `--trace-ir` does not replace the default
CESK replay. The structural verifiers do not claim a formal equivalence
proof. A path containing operations not supported by the structured IR
lifter (for example `Dup` in a short-circuit expression) can still run
through CESK's portable replay.

Set the CESK segment budget with `ExecutionOptions::suspend_after_steps`
to get an owning checkpoint. Use `ltrace::resume` with the original module
and the checkpoint to continue; it reapplies the same OSR policy but
starts a fresh trace cache. Guard exits differ from budget checkpoints:
guard recovery is automatic inside execution. A backend must preserve
the live state and resume PC; it must not replay effects that committed
prior to a guard.

This is a scalar interpreter frontend, not a general CCAMR-to-CESK
compiler or a replacement for the TraceML extension SDK. Rich VM heaps,
interpreter calls, user-written guard recovery, dynamic code objects,
formal proof passes, and general CCAMR-defined machine execution are
separate extensions.
