# 2. Semantic facets

Dynamo profiles four semantic facets: **analysis**, **rewrite**, **proof** and
**synthesis**. A *facet profile* is the declaration of one facet for one IR:
its CCAMR Lua script, its contracts, the Pebbles it binds to, and the
conditions under which its result may be used. The catalogues below are the
design space, not a claim that each profile is implemented. They are grouped so
that an agent can find the right Pebble for a new profile.

Representative profiles are set in bold; the example corpus under
[../examples/](../examples/README.md) instantiates a small subset of this
catalogue.

## 2.1 Analysis

An analysis profile produces facts. Its result is an approximation with an
explicit completeness condition; an exhausted budget returns `unknown`.

| Family | Profiles | Natural Pebbles |
| --- | --- | --- |
| Dataflow | **Dataflow analysis**: forward and backward analyses, reaching definitions, liveness, available expressions, very busy expressions | `wetstone/dataflow-analysis`, `firestone/libir` |
| Control flow | **Control-flow analysis**: CFG construction, dominator and post-dominator trees, natural loops, strongly connected components | `firestone/libir`, `wetstone/path-analysis` |
| Programs | Static analysis (faults and potentially erroneous behaviour); semantic analysis against a predefined semantics profile; optimization analysis for opportunity discovery | `wetstone`, `novostone/QueryBasedIR` |
| Proof support | **Proof-oriented analysis**: establishing facts and generating proof obligations, with SMT-LIB2 scripts provided or generated | `headstone/SMTLIB2`, `novostone/PCC` |
| Binary | Binary analysis: fact extraction, binary lifting, binary-to-binary translation, dynamic analysis, directed white/black/gray-box fuzzing | `sandstone/objchain`, `sandstone/decoder`, `limestone/bin2bin` |
| Registers | Register analysis: allocation, interference, liveness and register pressure through a register-transfer profile | `firestone/libregalloc`, `limestone/regtl` |
| Selection | Instruction selection analysis: applicable instruction patterns, their constraints and associated costs | `firestone/libisel`, `sandstone/archml` |
| Memory | Pointer and alias analysis: memory properties for optimization and memory-safety verification | `wetstone/alias-analysis`, `wetstone/pointer-analysis` |
| Types | Type-related analysis: inference, checking, refinement, subtyping, unification, kind inference and further type-theoretic possibilities | `firestone/libtype`, `flintstone/dialects` |
| Loops | Polyhedral analysis: iteration spaces and data dependencies of loops that meet the required criteria | `weighstone`, `firestone/libloop` |
| Abstraction | Abstract interpretation: approximating program semantics over predefined or synthesised abstract domains | `wetstone/abstract-interp`, `firestone/libeqsat` (optional adapter) |
| Effects | Effect analysis: side effects, purity, mutation, exceptions and interaction with the environment | `wetstone/models`, `firestone/libsema` |
| Ownership | Escape and lifetime analysis: scope, lifetime, ownership and escape behaviour of values and allocated objects | `moonstone/chisel`, `wetstone/pointer-analysis` |
| Symbolic | Symbolic and concolic execution: path constraints, reachable states and possible counterexamples | `wetstone/symbolic-exec`, `headstone/SMTLIB2` |
| Whole program | Interprocedural analysis: propagating and extracting facts across procedure boundaries | `wetstone/interprocedural`, `novostone/Datalog` |
| Cost | Cost and complexity analysis: execution time, space consumption, resource usage and computational complexity | `novostone/CostCC`, `firestone/libisched` |
| Dependence | Dependency analysis: data, control, memory and effect dependencies between computations | `firestone/libir`, `weighstone` |

## 2.2 Rewrite

A rewrite profile produces a new representation. It states preconditions and a
preservation contract; a rejected rewrite leaves the input untouched.

| Family | Profiles | Natural Pebbles |
| --- | --- | --- |
| Repair | Code repair: corrective transformations, with smart diagnostic messages suggesting how to fix an issue | `wetstone/repair-suggest`, `moonstone/syren` |
| Evaluation | Partial evaluation: evaluating portions of code with respect to known inputs into a residual program; metatracing: recording and rewriting interpreter traces for JIT compilation | `firestone/libvm`, `limestone/traceml` |
| Local optimization | **Dataflow optimization**: constant propagation, copy propagation, common subexpression elimination, dead-code elimination; **control-flow optimization**: branch elimination, jump threading, tail duplication, block merging | `blackstone/kernels`, `novostone/QueryBasedIR` |
| Loops | Loop transformations and code motion: LICM, hoisting, sinking, unrolling, fusion, fission, interchange, tiling | `firestone/libloop`, `weighstone` |
| Syntax | Desugaring; macro expansion; template expansion; pattern compilation to decision trees or decision DAGs | `headstone/CCAMR` (`meta`, `ppx`), `firestone/liblr` |
| Normal forms | Elaboration, normalization, canonicalization and simplification; closure conversion; lambda hoisting; lambda lifting; defunctionalization; CPS transformation; administrative and ANF transformations; **SSA construction and destruction** | `firestone/libcps`, `firestone/libir`, `flintstone/pass` |
| Specialization | Specialization and monomorphization; raising and lowering between levels of abstraction | `flintstone/dialects`, `cornerstone/Amalgam8` |
| Safety and runtime | Instrumentation for debugging, profiling, tracing, coverage and runtime verification; safety transformations (bounds checks, type guards, overflow checks) | `moonstone/prolific`, `moonstone/plaid` |
| Parallelism | Parallelization and vectorization; representation transformation (data layouts, calling conventions, boxing/unboxing) | `firestone/libcompute`, `limestone/schedrow` |
| Equivalence | Equality saturation: exploring equivalent representations through rewrite rules, then extracting by a cost profile; evaluational rewriting: evaluation as a sequence of reductions | `firestone/libeqsat`, `blackstone` |

## 2.3 Proof

A proof profile produces an obligation and a verdict. Verdicts are `proved`,
`disproved`, `unknown` and `trusted assumption`; an SMT timeout is never a
successful proof.

| Family | Profiles | Natural Pebbles |
| --- | --- | --- |
| Equivalence | Semantic equivalence of two fragments under a semantics profile; **semantic refinement** of a target against a source | `headstone/SMTLIB2`, `novostone/PCC` |
| Transformation | **Rewrite correctness** under associated preconditions; optimization correctness; translation validation between intermediate languages, representations or machine languages | `novostone/PCC`, `wetstone/verification` |
| Type systems | Type soundness: progress and preservation for a type system and operational semantics | `firestone/libtype`, `flintstone/dialects` |
| Safety | Memory safety (invalid accesses, out-of-bounds, use-after-free, double-free); arithmetic safety (overflow, underflow, division by zero); absence of specified undefined or illegal states | `wetstone/verification`, `weighstone` |
| Contracts | **Contract verification** (preconditions, postconditions, assertions, invariants); loop invariant verification (initiation, preservation, sufficiency); termination and total correctness | `headstone/SMTLIB2`, `novostone/PCC` |
| Concurrency | Race freedom, deadlock freedom and linearizability under a specified concurrency and memory model | `moonstone/plaid`, `wetstone/verification` |
| Security | Information-flow verification: non-interference, confidentiality and related properties | `wetstone/path-analysis` |
| Resources | Resource-bound verification: upper or lower bounds on time, memory, stack and other resources | `novostone/CostCC`, `moonstone/mahak` |
| Rewrite systems | Termination, confluence, local confluence and correctness of critical-pair resolution | `firestone/libtrs`, `novostone/QueryBasedIR` |
| Foundations | Analysis soundness: conservative approximation of the intended property; ABI and ISA conformance: calling conventions, register constraints, memory layouts and instruction semantics | `cornerstone/Archon`, `sandstone` |
| Certificates | **Proof-carrying code**: associating generated or rewritten code with independently checkable proofs or certificates | `novostone/PCC`, `third_party/satie` |

## 2.4 Synthesis

A synthesis profile produces a candidate — a program, rule, pass, domain or
schedule — that is checked before adoption. SMT-LIB2 is the language of the
constraints; the solver is the reasoning engine; Dynamo orchestrates the search.

| Family | Profiles | Natural Pebbles |
| --- | --- | --- |
| Programs | Program synthesis from semantic specifications, constraints or input/output examples; syntax-guided synthesis (SyGuS) from a specification and a grammar of admissible programs; counterexample-guided inductive synthesis (CEGIS) | `headstone/SMTLIB2`, `moonstone/supersonic` |
| Code generation | **Superoptimization**: semantically valid instruction sequences minimising instruction count, latency, code size, register pressure or energy; "universal instruction selection": pairing SAT/SMT, target instruction semantics and cost profiles for arbitrary target architectures | `headstone/SMTLIB2`, `firestone/libisel`, `sandstone/archml` |
| Allocation and scheduling | Register allocation synthesis subject to interference, architectural, spilling and cost constraints; instruction scheduling synthesis subject to dependency and architectural constraints | `firestone/libregalloc`, `limestone/schedrow` |
| Rules and passes | Rewrite-rule synthesis; optimization-pass synthesis; pass-pipeline synthesis for a stated objective | `blackstone`, `novostone/QueryBasedIR` |
| Analyses | Analysis synthesis (transfer functions, abstract transformers, inference rules); abstract-domain synthesis; invariant synthesis; contract synthesis; ranking-function synthesis | `wetstone/abstract-interp`, `novostone/Datalog` |
| Proof | Proof synthesis: proof terms, certificates, inductive arguments or sequences of proof steps | `novostone/PCC` |
| Repair and tests | Program repair synthesis: patches satisfying a specification while preserving other properties; test-case synthesis: concrete inputs, execution paths and counterexamples from path constraints | `wetstone/repair-suggest`, `wetstone/symbolic-exec` |
| Execution machinery | Interpreter synthesis from an operational semantics profile; compiler and backend synthesis: translation rules, selectors, lowering and code generators | `cornerstone/LLSynth`, `novostone/ActionSemantics` |
| Representations | **IR synthesis**: domain-specific intermediate languages, instruction sets, representations and semantic rules; IR translation synthesis between independently specified representations; data representation synthesis (layouts, encodings, tagging schemes); algorithm synthesis from mathematical or relational specifications | `firestone/libdsl`, `flintstone/dialects`, `cornerstone/ASDL` |

## 2.5 Composition

The facets are not independent pipelines. A typical sequence is:

1. an **analysis** profile establishes the facts a rewrite needs;
2. a **rewrite** profile proposes a transformation and states its
   preconditions;
3. a **proof** profile discharges the equivalence or refinement obligation;
4. a **synthesis** profile searches for a cheaper candidate, which returns to
   step 3 for validation;
5. accepted results become contracts, so the next project starts with a known
   set of facts rather than an empty one.

This is the principal interaction between synthesis, proof, analysis and
rewrite, and it is the reason Dynamo keeps all four facets in one database
rather than four unrelated file formats. The SMT-based superoptimization loop
and its relationship to proof-carrying code are described in
[06-verification.md](06-verification.md).
