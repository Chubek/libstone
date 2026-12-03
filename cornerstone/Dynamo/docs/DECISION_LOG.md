# Architectural decision log

Decisions are made in the transient coordination memory
(`/dev/shm/dynamo/<run-id>/decisions/`) and mirrored here because shared memory
is transient (instruction 16). Maintained by A12; seeded by A00.

| ADR | Title | Status |
| --- | --- | --- |
| ADR-001 | Canonical semantic model as the single authoritative source (`dynamo::sem::SemanticModel`, `semantic.hpp`) | Accepted |
| ADR-002 | Header-only, independently-compilable facet modules (parallel-safe) | Accepted |
| ADR-003 | Strongly typed verdicts + versioned, independently checkable certificates; fix `expect:sat` | Accepted |
| ADR-004 | Resource budgets across generation and verification; lazy bounded synthesis; UB-free modular arithmetic | Accepted |
| ADR-005 | Backwards compatibility with `dynamo.ir/v1`; new IR via public declarations; verified lowering; opt-in benchmarking | Accepted |

Details live alongside each ADR in the coordination directory; this log is the
persistent record. New decisions must be appended here by A12 with status and date.
