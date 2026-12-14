# ZynxProto Development Roadmap

This roadmap is written as if ZynxProto is a **real, long‑lived systems project**, not a weekend library.  
It is organized by **maturity phases**, with explicit **goals, deliverables, exit criteria, and risk notes**.

---

## Phase 0 — Foundation & Governance (Weeks 0–4)

### Goals
- Freeze core philosophy
- Eliminate ambiguity
- Prevent future regret

### Deliverables
- Written design doctrine (non‑negotiable principles)
  - Deterministic binary format
  - Schema‑first governance
  - Immutability guarantees
- Final project name decision
- License selection (recommended: Apache‑2.0 or MIT)
- Public repository creation
- Contribution guidelines
- Versioning policy (SemVer + schema version rules)
- Compatibility matrix definition

### Exit Criteria
- Core design accepted
- No unresolved architectural questions
- Clear “won’t do” list

### Risks
- Over‑engineering
- Bikeshedding naming and syntax
- Design drift

---

## Phase 1 — Schema Definition System (ZSD) (Weeks 4–8)

### Goals
- Make schemas boring, strict, and undeniable

### Deliverables
- ZSD grammar frozen
- ZSD parser (`libzsd`)
- AST representation
- Semantic validator
- Compatibility checker
- Canonicalizer
- Deterministic fingerprinting
- Golden test suite

### Exit Criteria
- Same schema → same fingerprint everywhere
- Schema evolution rules enforced centrally
- No runtime dependency on ZSD

### Risks
- Grammar churn
- Underspecified compatibility rules

---

## Phase 2 — Wire Format Core (ZBXF) (Weeks 8–12)

### Goals
- Lock the bytes forever

### Deliverables
- Binary envelope specification
- Field key encoding
- Wire type handling
- Canonical encoding enforcement
- Unknown field skipping logic
- Formal binary spec document
- Cross‑language goldens

### Exit Criteria
- Byte‑for‑byte deterministic encoding
- Unknown fields never break decoding
- Any future change requires a new major format version

### Risks
- Accidental ambiguity
- Performance pitfalls

---

## Phase 3 — Core Runtime Library (C) (Weeks 12–18)

### Goals
- Make encoding/decoding rock‑solid, fast, and minimal

### Deliverables
- `libzynxproto`
- Encoder/decoder
- Varint & zigzag logic
- Bounds‑checked parsing
- Zero‑copy read paths (where possible)
- Defensive error handling
- Memory safety tests (ASAN/UBSAN)

### Exit Criteria
- Fuzz‑safe
- No heap corruption
- Predictable performance

### Risks
- API instability
- Unsafe parsing shortcuts

---

## Phase 4 — Code Generator (`zynxgen`) (Weeks 18–22)

### Goals
- Make schemas usable in real programs

### Deliverables
- ZSD → C code generator
- Generated headers and sources
- Stable ABI guarantees
- Optional reflection metadata
- Deterministic outputs
- CI‑validated golden outputs

### Exit Criteria
- Zero handwritten encode/decode in apps
- Schema change → obvious code diff

### Risks
- Leaking schema intent into runtime
- Codegen complexity explosion

---

## Phase 5 — Schema Registry (`zynxd`) (Weeks 22–28)

### Goals
- Centralize trust and governance

### Deliverables
- Registry daemon
- Persistent storage
- Registration API
- Retrieval API
- Compatibility validation endpoints
- Audit log
- Offline snapshot export

### Exit Criteria
- Schema registration is boring and reliable
- Version conflicts are impossible to hide
- Registry is schema‑text authoritative

### Risks
- Overbuilding registry features
- Making registry optional (don’t)

---

## Phase 6 — Ecosystem Tools (Weeks 28–34)

### Goals
- Make ZynxProto operable at scale

### Deliverables
- `zynxschemactl` (manage registry)
- `zynxlint` (schema validation)
- `zynxcompat` (compatibility checks)
- `zynxdump` (inspect binaries)
- `zynxhexdump`
- `zynxinfo` (schema introspection)
- `zynxgrep`
- CI helpers

### Exit Criteria
- Debugging without custom scripts
- Registry introspection possible via CLI

### Risks
- Tool sprawl
- Inconsistent UX

---

## Phase 7 — Bindings & Portability (Weeks 34–42)

### Goals
- Prove polyglot viability

### Deliverables
- Language‑agnostic IR
- C++ bindings
- Rust bindings
- Python bindings (read‑only first)
- Cross‑language decode tests

### Exit Criteria
- Byte‑compatibility across languages
- No schema reinterpretation

### Risks
- Runtime reflection creep
- Divergent semantics

---

## Phase 8 — Performance & Hardening (Weeks 42–48)

### Goals
- Make it trusted infrastructure

### Deliverables
- Extensive fuzzing
- Benchmark suite
- Memory profiling
- DOS resistance audits
- Large‑schema stress tests
- Zero‑copy decode optimizations

### Exit Criteria
- Stable under malformed input
- Acceptable latency under load
- Regressions detectable

### Risks
- Premature optimization
- Breaking API for speed

---

## Phase 9 — Documentation & Adoption (Weeks 48–52)

### Goals
- Make ZynxProto teachable and boring

### Deliverables
- Formal spec documents
- Architecture diagrams
- Migration guides
- Best practice docs
- Real‑world examples
- Comparison with Protobuf/Avro/Cap’n Proto

### Exit Criteria
- New user can be productive in one day
- Design intent is hard to misunderstand

### Risks
- Docs lagging implementation
- Overpromising features

---

## Phase 10 — Long‑Term Evolution (Ongoing)

### Goals
- Keep promises forever

### Guardrails
- No breaking wire changes
- Schema evolution only via registry
- Deprecation over deletion
- Explicit major versions only

### Future Considerations
- Alternative wire variants
- Optional compression codecs
- Hardware‑friendly decoding
- WASM execution targets

---

## Visual Mental Model

ZSD ──▶ Registry ──▶ Codegen ──▶ Runtime ──▶ Wire
 ↑                               ↓
 └──────── Compatibility ────────┘


---

## Final Summary

ZynxProto’s development roadmap emphasizes **early immutability, centralized governance, strong tooling, and progressive ecosystem growth**, starting with an unambiguous schema definition language and binary format, followed by rock‑solid runtime libraries, authoritative schema registry infrastructure, and finally multi‑language support and production hardening—ensuring that once data meaning is published, it never drifts, breaks, or surprises consumers.

---

If you want, next we can:
- Turn this into a **milestone tracker**
- Define **MVP vs 1.0 cut**
- Map this into **CI/CD pipelines**
- Identify **what to prototype first**
- Compare this roadmap to **Protobuf’s historical evolution**

Just say which direction you want to go.