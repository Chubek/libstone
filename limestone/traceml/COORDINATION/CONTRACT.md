# TraceML architectural contract (v1)

This contract records the layering and ownership boundaries. The installed
headers specify the exact interface. Approved revisions are recorded in the
message ledger; proposed behavior is not an implementation claim.

## 1. Layering

```text
TraceML source (S-expression)
      |  W1  frontend: parse, resolve, type-check, source locations
      v
TraceLambda IR            (W1)   lambda + metatracing + effects, typed
      |  W1  verified lowering
      v
CESK-Theta tape           (W2)   executable instruction tape, dynamic storage
      |  W3  recording + trace IR
      v
Structured trace IR       (W3)   typed vregs, guards, deopt metadata
      |  W4  native lowering
      v
AMD64 machine code        (W4)   optional tier; portable engine is the reference
```

MetaKrivine remains authoritative for existing TraceML source. CESK-Theta
defines tape semantics; source lowering must preserve the declared evaluation
strategy. The structured trace interpreter defines the native subset's reference
semantics. A tier must either preserve its input IR's semantics or reject the
unsupported construct.

## 2. What is genuinely implemented today (baseline, verified)

| Capability | Status |
| --- | --- |
| S-expression frontend, `lambda`/`if`/`begin`, offsets | working |
| Lazy call-by-name MetaKrivine evaluator, int64 only | working |
| Execution events, guard snapshots, guard resume | working |
| C99 emitter + pure-C runtime (`libtraceml`) | working |
| C ABI for source evaluation and native-call adapters | working |
| CESK-Theta tape interpreter, int64 cells | working |
| Loop metatracing: hotness, one trace/header, predecoded handlers, 3 guard kinds, side exits | working |
| Native trace compilation | **absent** (only a test-local runtime-call trampoline) |
| TraceLambda → CESK lowering | **absent** |
| Types other than int64 | **absent** |
| Heap, GC, foreign calls, exceptions, suspension | **absent** |
| Trace IR, optimization, deopt metadata, bridges | **absent** |

Do not describe an absent capability as present. Do not describe event recording
as metatracing, and do not describe the portable trace engine as a JIT.

## 3. Shared foundation (supervisor-owned, frozen)

These files define the interfaces between layers. Existing declarations must not
change; additive extension is allowed only as noted.

| File | Purpose | Extension policy |
| --- | --- | --- |
| `lang/value.hpp` / `.cpp` | typed value and type model | W1 may add helpers; layout frozen |
| `trace_ir.hpp` | trace IR opcodes, `Inst`, `GuardInfo`, `DeoptSlot`, `Trace` | W3 may append opcodes/fields |
| `jit.hpp` | native backend interface, `TraceContext`, ABI | W4 owns, API changes require coordination |
| `cesk_theta.hpp` | tape, machine state, options, opcodes | W2 may append opcodes/fields |

### 3.1 CESK-Theta v2 additions (contract)

* Opcodes appended after `Stop`: `Mod BitAnd BitOr BitXor Shl Shr MakeTuple
  TupleGet MakeRecord RecordGet MakeVariant VariantTag VariantValue CallForeign
  Throw Suspend`.
* A runtime reference has a provenance tag separate from its integer payload.
  Integer cells retain the full signed 64-bit range. The legacy closure mode
  still interprets integer handles as required by existing tapes.
* `ExecutionOptions::Limits` — zero means unlimited. Exceeding a limit is
  `ResourceLimit`, never a crash or silent truncation.
* `suspend_after_steps` returns an owning checkpoint; `resume(result, options)`
  continues using its immutable tape and state. Updated options govern the next
  segment; guest exceptions carry a value but no resumable checkpoint.
* `collect(state, options)` marks reachable typed state and compacts the store,
  closure table and heap, remapping reachable references. Legacy numeric closure
  mode cannot soundly distinguish all references and rejects collection.
* `foreigns` are indexed by `CallForeign`'s operand and are never reordered or
  eliminated by a trace when `observable` is true.

### 3.2 Trace IR contract

* Values live in virtual registers from 1; 0 is void.
* Red state is only reachable through `LoadSlot`/`StoreSlot`/`LoadStack`/
  `StoreStack`. Recording never bakes a red value into the trace.
* Every red-dependent control decision is a `Guard`/`GuardTrue`/`GuardType`
  with a unique id and a `GuardInfo` carrying `resume_pc` and `DeoptSlot`s.
* A failed guard leaves the guarded CESK instruction **unexecuted**; the
  interpreter resumes at `resume_pc`. Prior operations stay committed.
* `optimize()` must never remove a guard whose failure is observable, never
  reorder effectful operations, and never eliminate a `Call` to an observable
  foreign operation.

### 3.3 Native backend contract

* Supported target: AMD64 System V only, and only when `available()` is true.
* `compile()` returns `Unsupported` for any opcode it cannot lower; it must not
  emit incorrect code.
* Executable memory is `PROT_READ|PROT_WRITE` while filling, then
  `PROT_READ|PROT_EXEC`; the instruction cache is synchronised before entry.
* Generated code validates `TraceContext` bounds before every store/stack
  access and returns the failing guard id; it never dereferences an
  out-of-range slot.
* The portable engine stays the default and the fallback.

## 4. Ownership

| Worker | Owns (write) | Reads (never writes) |
| --- | --- | --- |
| W1 | `lang/ast.*`, `lang/tracelambda.*`, `lang/lower.*`, `lang/typecheck.*`, `TraceSource.g`, `TraceSource.asdl`, `source.cpp`, `cmake/w1.cmake` | `lang/value.*`, `cesk_theta.hpp` |
| W2 | `cesk_theta.cpp`, `cmake/w2.cmake` | `lang/value.*`, `cesk_theta.hpp` |
| W3 | `trace_ir.cpp`, `tracer.*`, `cmake/w3.cmake` | `trace_ir.hpp`, `cesk_theta.hpp` |
| W4 | `jit.cpp`, `cmake/w4.cmake` | `jit.hpp`, `trace_ir.hpp` |
| W5 | `capi.*`, `include/traceml/*.h`, `c99.*`, `runtime.c`, `serialize.*`, `bindings/python/*`, `cmake/w5.cmake` | everything public |
| W6 | `tests/*`, `bench/*`, `docs/*`, `cmake/w6.cmake` | everything public |

`CMakeLists.txt` is supervisor-owned. Workers add sources through their own
`cmake/wN.cmake` fragment, which is globbed by the parent build.

## 5. Compatibility rules

1. Existing public functions in `traceml.hpp`, `native.hpp`, `cesk_theta.hpp`
   keep their signature and semantics.
2. Existing tests must keep passing unchanged. If a test must change, the
   change is a `proposal` and must be justified as a semantic fix.
3. New behaviour is additive: new headers, new functions, new opcodes at the
   end of an enum.
4. Every new capability needs a test that fails without it.

## 6. Definition of done for a worker

* Sources compile with `-Wall -Wextra` and no new warnings.
* New tests are registered through the worker's CMake fragment and pass.
* `ctest -R traceml` passes in the worker's worktree.
* Documentation for the new public surface is written.
* A `progress` message with the exact commands and results is sent.
* No placeholder, stub, or "not implemented" path is left reachable without an
  explicit `Unsupported` error and a documented limitation.
