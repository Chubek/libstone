# TraceML dependency graph and interface ledger

## 1. Build dependency graph (targets)

```text
limestone_foundation
        ^
        |
     unisel
        ^
        |
     traceml  <---- traceml_runtime (pure C99, independent)
        ^
        |
 limestone_traceml_api  (C ABI, W5)
        ^
        |
  limestone_core / traceml-cli / tests
```

`traceml_runtime` must stay free of C++ and of any Limestone pipeline
dependency. Generated C99 units link only `libtraceml`.

## 2. Internal module graph

```text
lang/value.hpp  (frozen foundation)
   |      |       |
   |      |       +--> trace_ir.hpp --> jit.hpp
   |      |                              ^
   |      +--> cesk_theta.hpp -----------+ (W3 records, W4 compiles)
   |
   +--> lang/ast.hpp --> lang/tracelambda.hpp --> lang/lower.hpp
                                                    |
                                                    v
                                              cesk_theta tape
```

## 3. Interface ledger

Every cross-worker interface is listed with its owner, its consumers, and its
stability.

| Interface | Owner | Consumers | Stability |
| --- | --- | --- | --- |
| `lang::Value`, `lang::Type` | supervisor (frozen) | W1 W2 W3 W4 W5 W6 | frozen |
| `cesk_theta::Opcode`, `MachineState`, `ExecutionOptions`, `ExecutionResult` | supervisor (contract) / W2 (implementation) | W1 W3 W4 W5 W6 | append-only |
| `cesk_theta::execute/resume/collect/verify_extended` | W2 | W1 W3 W4 W5 W6 | additive |
| `trace_ir::Inst/GuardInfo/Trace/Op` | supervisor (contract) / W3 (implementation) | W4 W6 | append-only |
| `trace_ir::verify/print/optimize` | W3 | W4 W6 | additive |
| `jit::compile/run/available/TraceContext` | W4 | W5 W6 | additive |
| `traceml::Program`, `execute`, `lower_runtime` | existing (frozen) | W1 W5 W6 | frozen |
| `lang::tracelambda::Module` + lowering | W1 | W2 W3 W6 | additive |
| C ABI v2 (`include/traceml/*.h`) | W5 | W6, external | versioned |

## 4. Dependency requests in flight

Tracked through `dependency_request` messages. The current expected edges:

| Requester | Needs | From | Why |
| --- | --- | --- | --- |
| W1 | `cesk_theta` v2 opcode semantics | W2 | lowering emits heap/foreign/suspend ops |
| W3 | `cesk_theta` v2 state + foreign contract | W2 | recording reads live machine state |
| W4 | `trace_ir` v1 opcode set + `GuardInfo` | W3 | code generation |
| W5 | `jit` availability + `trace_ir` printing | W4 W3 | embedding surface |
| W6 | every public header and test hook | all | test matrix |

## 5. Integration order (supervisor)

1. W2 (machine substrate) — unblocks W1 lowering and W3 recording.
2. W1 (frontend/IR/lowering) — unblocks end-to-end tape execution tests.
3. W3 (trace IR) — unblocks W4.
4. W4 (native tier) — unblocks W5 native embedding and W6 differential tests.
5. W5 (embedding/serialization) — independent of 3/4 for the C ABI core.
6. W6 (tests/docs/bench) — continuous; final gate.

Integration is incremental: after each worker lands, the supervisor rebuilds and
runs the whole `traceml` test set before merging the next worker.
