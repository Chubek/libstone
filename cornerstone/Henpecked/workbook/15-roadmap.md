# 15 — Implementation roadmap

Each phase is an acceptance gate, not a calendar estimate. Maintain a status matrix; all production phases are currently proposed.

| Phase | Deliverable | Exit gate |
|---|---|---|
| P0 | Repository integration plan, formal foundation and TCB inventory | review soundness and build conventions |
| P1 | Implicational kernel, explicit proof DAG | identity/composition checked, invalid rules rejected |
| P2 | Simply typed HOL foundation, equality, definitions | typed substitution, congruence, conservative extensions tested; axioms pinned |
| P3 | HPIR-L and independent hencheck | replay exact theory and reject malformed artifacts |
| P4 | Parser, elaborator, theorem environment, HPIR-H/M | syntax/type errors and open goals handled; all admitted results replayed |
| P5 | Tactics, rewriting, standard library | proof corpus of basic math, deterministic bounded search |
| P6 | SAT/SMT, arithmetic and e-graph certificates | known valid/invalid certificates, checked translation and no raw UNSAT admission |
| P7 | PCC and Wetstone adapters | checked source/target equivalence for documented IR subset |
| P8 | CCAMR/Xtl, CLI/LSP, packages | pinned reproducible build, isolated extensions, stale revisions handled |
| P9 | Separate DTT kernel | universe/positivity/termination gates, independent checker |
| P10 | Verified extraction, advanced dialects and other adapters | explicit semantics and independently checkable proof corpus |

## Suggested issue backlog
- HP-001 formal judgment/rules and assumptions policy
- HP-002 immutable typed AST and substitution
- HP-003 minimal theorem checker
- HP-004 theory identity and definitional extensions
- HP-005 kernel artifact format and reader
- HP-006 parser, diagnostics and grammar corpus
- HP-007 elaboration and proof-state refinements
- HP-008 primitive tactics and proof combinators
- HP-009 proof-producing simplifier
- HP-010 theorem indexing and bounded search
- HP-011 certificate replay and sound encoding
- HP-012 PCC semantic adapter and endpoint binding
- HP-013 LibSynth and e-graph proof paths
- HP-014 packaging/build locking and LSP integration
- HP-015 DTT soundness specification
- HP-016 inductive types and recursion checking
- HP-017 extraction and semantic verification

## Milestone report template
For each issue record source files, exact theorem/fragment or interface, tests executed, assumptions, unsupported cases, dependencies, and reproducible commands. Status: NOT IMPLEMENTED / PARTIAL / IMPLEMENTED / VERIFIED (specify verification scope). Test success is not a proof of implementation soundness.

Final gate: no fake proof admission, no incomplete theorem marked checked, no unchecked solver proof accepted, no hidden axioms, no claims beyond modeled semantics, and repeatable independent replay.
