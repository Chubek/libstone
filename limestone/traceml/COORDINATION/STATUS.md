# TraceML implementation-status ledger

Updated by the supervisor at each integration point. `verified` means there is
an automated test in this repository that exercises the behaviour and passes.

Status values: `absent`, `partial`, `implemented`, `verified`, `deferred`.

| Area | Baseline | Current | Evidence |
| --- | --- | --- | --- |
| S-expression frontend + offsets | verified | verified | `traceml-c99`, `traceml` |
| MetaKrivine lazy evaluator (int64) | verified | verified | `traceml-c99`, `traceml` |
| Guard snapshots / resume / recovery | verified | verified | `traceml-native` |
| C99 emitter + pure C runtime | verified | verified | `traceml-c99` |
| C ABI (source evaluation) | verified | verified | `traceml-c-api` |
| CESK-Theta tape interpreter (int64) | verified | verified | `traceml-cesk-theta` |
| Loop metatracing (single trace/header) | verified | verified | `traceml-cesk-theta` |
| Typed value model (bool/int/float/string/tuple/record/union) | absent | implemented | `traceml-lang-value` |
| TraceLambda IR + verifier + printer | absent | absent | — |
| TraceLambda → CESK lowering | absent | absent | — |
| CESK v2 heap / foreign / exception / suspension | absent | absent | — |
| CESK dynamic storage + reclamation | absent | absent | — |
| Structured trace IR + optimizer | absent | absent | — |
| Deoptimization metadata | absent | absent | — |
| Side-exit bridges / trace stitching | absent | absent | — |
| Native AMD64 trace compilation | absent | absent | — |
| Portable serialization of programs/traces | absent | absent | — |
| Python bindings | absent | absent | — |
| Differential tier testing | absent | absent | — |
| Benchmarks | absent | absent | — |

## Worker ledger

| Worker | Subsystem | State | Last message |
| --- | --- | --- | --- |
| W1 | Frontend, TraceLambda, lowering | started | — |
| W2 | CESK-Theta machine, values, memory | started | — |
| W3 | Metatracing, trace IR, deopt | started | — |
| W4 | Native compilation (AMD64) | started | — |
| W5 | Embedding, C ABI, C99, serialization | started | — |
| W6 | Tests, benchmarks, docs, build | started | — |
