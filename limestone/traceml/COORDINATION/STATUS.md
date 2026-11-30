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
| Typed value construction (bool/int/float/string/tuple/record/union) | absent | implemented | Declared union and record invariants checked by `traceml`; rich values are not uniform across tiers |
| Typed TraceLambda IR, verifier, printer and lowering | absent | verified | `traceml-tracelambda`; checked integers and higher-order monomorphic functions |
| CESK heap, foreign callbacks, terminal exceptions and suspension | absent | verified | `traceml-cesk-runtime` |
| CESK configurable storage and typed reclamation | absent | verified | `traceml-cesk-runtime`; legacy untagged closures excluded |
| Structured trace IR, optimizer and explicit replay | absent | verified | `traceml-structured-ir`, `traceml-w6-optimized-trace-differential` |
| Scalar recovery and precise guarded exits | partial | verified | `traceml-structured-ir`, `traceml-jit`; complete arbitrary native CESK frames are deferred |
| Trace-tree bridges / stitching / native hot-loop dispatch | absent | deferred | The built-in prebound tier runs automatically; structured/native tiers are explicit |
| Native AMD64 System V scalar trace compilation | absent | verified | `traceml-jit`, `traceml-w6-amd64-differential` |
| Portable tape serialization | absent | verified | `traceml-tape-api`; no serialized live state or compiled traces |
| Python tape binding | absent | verified | `traceml-python-tape` with optional SWIG module |
| Differential tier testing | partial | verified | Deterministic source/C99, hot/cold tape and portable/native tests |
| Benchmarks | absent | partial | Opt-in elapsed time per guest step through a single countdown workload |

## Worker ledger

| Worker | Subsystem | State | Last message |
| --- | --- | --- | --- |
| W1 | Frontend, TraceLambda, lowering | integrated | `d5010e3d6` |
| W2 | CESK-Theta machine, values, memory | integrated | `3dd1d56f4`, `c784a794e` |
| W3 | Metatracing, trace IR, deopt | integrated | `e21b92111`, `ac7f932e5`, `6d5e45eb9` |
| W4 | Native compilation (AMD64) | integrated | `aea374e5b` |
| W5 | Embedding, C ABI, C99, serialization | integrated | `9993b30a7` |
| W6 | Tests, benchmarks, docs, build | integrated | `6175cc8e0`, `f9d9d3890` |

Commit IDs in this table identify worker revisions before integration. The
archived [IPC messages](messages.jsonl) contain the proposals, decisions,
dependency handoffs, and worker verification results.
