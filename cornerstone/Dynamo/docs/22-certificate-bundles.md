# 22 — Certificate bundles: versioned multi-artifact records, offline replay and the seven outcomes

Protocols: `dynamo.certificate-bundle/v1` (`version: 1`) and
`dynamo.certificate-bundle/v2` (`version: 2`).
Report protocol: `dynamo.certificate-bundle-report/v1`.
Implementation: `host/include/dynamo/bundle.hpp` (header-only), tool
`host/src/bundle_tool.cpp` (`dynamo-bundle`), tests
`host/tests/bundle_replay_test.cpp` and `host/tests/bundle_cli.py`.

Status: implemented and tested. A bundle records **one strict run** — the
inputs byte-exact, every artifact with a stable ID and a canonical payload, the
stage graph that actually executed, each stage's obligation/evidence
scheme/verdict, and each artifact's derivation. `export_bundle` refuses to write
a record that `import_bundle` would refuse.

## 22.1 What a bundle contains

| Field | Meaning |
| --- | --- |
| `protocol`, `version` | The matching protocol string and version integer (1 or 2). Other pairs are refused. |
| `binding_model` | V2 only: the exact canonical semantic model document from the host. |
| `producer` | `{name, version}` of the tool that exported the bundle. No timestamp: bundles are reproducible byte-for-byte. |
| `pipeline` | the pipeline name, recorded verbatim (may be empty). |
| `order` | the stages that actually ran, in execution order. This is the only array whose order is semantic. |
| `inputs` | the original documents, byte-exact, with `type` and a content hash. |
| `stages` | per stage: `obligation`, `kind`, `scheme` (evidence scheme), `outcome`, `source`, `target`, `certificate`, `rules`, `evidence` digest, `domain`, `needs`, `produces`, `producer`. |
| `artifacts` | per artifact: `id`, `name`, `type`, `payload`, `content_hash`, `provenance`, `producer`, `derived_from` (name + **id** + provenance of every input), `proof_required`, `authorized`, `outcome`. |
| `trust` | explicit, recorded trust decisions: `{subject, decision, reason, by}`. |
| `summary` | counts per outcome class over the artifacts. All seven keys are always present, including zeros. |

`derived_from` names the synthetic `@certificate` dependency exactly as
`strict::execute_strict` records it, so the authorizing certificate is part of
the artifact's provenance, not an unrecorded side channel.

V2 exports require the original `pipeline-document` input. Import checks the
recorded stage order, dependencies, artifact types and obligation against that
schedule. A `dynamo.pipeline-replay/v2` term certificate binds byte-exact
source and target payloads and producer identities, the model document and the
fixed pure total bit-vector scope. Replay checks the exact domain and derives
the permitted evidence scheme from the terms. The scope admits no assumptions.
V1 remains readable for legacy term-only replay; it does not carry this
additional binding. Neither format authenticates the publisher.

`scalar-operation-equivalence` is a lowering obligation over two closed
`dynamo.strict-operation/v1` payloads. Replay validates both embedded models
and re-derives each operation's result term from its exact operand bindings.
It covers pure scalar operation applications; other lowering representations
require a separate payload checker, such as the restricted native body checker.

## 22.2 Canonical encoding

A bundle is *bytes*, not a JSON dialect.

* Object keys are sorted bytewise; no whitespace is emitted.
* Integers are shortest-form decimal. A digest wider than 63 bits is carried as
  a decimal **string**, because `json::J` stores signed 64-bit integers.
* Semantic sets are sorted: `inputs`, `artifacts`, `stages[].needs`,
  `stages[].produces`, `stages[].rules`, `domain.variables`,
  `artifacts[].derived_from`, `trust`. Only `order` preserves a meaningful
  sequence.
* Nothing depends on the wall clock, the locale, the environment or the process.

`import_bundle` re-serialises the model it parsed and requires the result to
equal the input bytes. That single gate is what makes `export → import →
export` byte-identical (measured in the test), and it is why a non-canonical
number such as `"version":01`, a leading space, or an unsorted array is refused
with `bundle.not-canonical` rather than quietly normalised.

Two bundles that describe the same run serialise identically. Two bundles that
describe different runs never do: the payloads, the provenance seals and the
`order` differ.

## 22.3 Stable IDs and the collision rule

```
artifact.id  = stable_id("dynamo.bundle-artifact/v1|" + name + "|" + type + "|" + payload)
content_hash = strict::content_hash_of(type, payload)      # "dynamo.artifact/v1|type|payload"
provenance   = strict::provenance_seal(producer, type, payload, inputs)
```

* **Artifact identity is `(name, type, payload)`.** Two artifacts with the same
  name, type and payload collide *by identity* — that collision is intentional,
  and it is what makes a re-export byte-identical.
* **Content identity is `(type, payload)`.** Two artifacts with equal payloads
  but different names share `content_hash` and differ in `id`. That collision is
  also intentional: `source` and `final` in the W08 fixture carry identical
  bytes, and the bundle records both.
* **Unequal payloads never share an `id`.** `import_bundle` recomputes every
  `id`, every `content_hash` and every provenance seal, and refuses any
  mismatch (`bundle.id-mismatch`, `bundle.hash-mismatch`,
  `bundle.provenance-mismatch`). A mutated payload under a reused id is
  therefore refused, not merged.
* A duplicate `id` inside one bundle is refused (`bundle.duplicate-artifact-id`)
  before ids are even recomputed, so a copy of an artifact entry cannot hide
  behind a second name.
* Identity is checked wherever it affects authorization: a stage's `source`,
  `target` and `certificate` references are resolved by name *and* by
  recomputed id/provenance, and a dependency's recorded `id` must equal the
  referenced artifact's recomputed id.

Because identity is a 64-bit FNV-1a digest, a collision is possible in
principle. The audit exists so that a collision is *detected*: two records that
share an id must be byte-identical, and an edited artifact that keeps its seal
is refused (`bundle.hash-collision`).

## 22.4 The seven outcomes

`enum class dynamo::sem::a10::bundle::Outcome`.

| Outcome | JSON | Meaning |
| --- | --- | --- |
| `Proved` | `proved` | the obligation was re-derived here; **the only authorizing outcome** |
| `Trusted` | `trusted` | accepted under an explicit, recorded trust decision (native hook, declared assumption); never proof |
| `Sampled` | `sampled` | evidence from one execution, a completed analysis, or a discovered candidate |
| `Disproved` | `disproved` | a counterexample or a trap where the obligation required totality |
| `Unsupported` | `unsupported` | outside the fragment this checker can decide (effectful witness, unknown scheme, missing solver) |
| `BudgetExhausted` | `budget-exhausted` | solver timeout, exceeded work/domain budget, partially completed analysis |
| `Malformed` | `malformed` | the record itself is corrupt: bad JSON, wrong protocol/version, dangling reference, id/hash mismatch, truncated certificate |

**Rules.** Only `Proved` may ever satisfy a dependent obligation. `Trusted`
requires an explicit, recorded trust decision naming the stage or artifact;
without that record a `trusted` claim is refused at import
(`bundle.untrusted-claim`) and can never authorize. Replay additionally
downgrades any stage whose proof-required input is not itself proved
(`Unsupported` with the input named), so proof never flows through a sampled or
trusted artifact.

### Mapping table (total; no `default:` hides a new enumerator)

| Input value | Outcome |
| --- | --- |
| `sem::Verdict::Proved`, `Certified` | `Proved` |
| `sem::Verdict::Disproved` | `Disproved` |
| `sem::Verdict::Unknown` (no reason supplied) | `Unsupported` |
| `sem::Verdict::Conditional`, `TrustedAssumption` | `Trusted` |
| `sem::Verdict::Error` | `Malformed` |
| `cert::ReplayStatus::Proved` | `Proved` |
| `cert::ReplayStatus::Disproved` | `Disproved` |
| `cert::ReplayStatus::Unknown` (no reason supplied) | `Unsupported` |
| `cert::ReplayStatus::Error` | `Malformed` |
| `strict::ReplayStatus::Verified` | `Proved` |
| `strict::ReplayStatus::Rejected` | `Malformed` without a reason; the classified result distinguishes concrete refutation, unsupported semantics and malformed evidence |
| `strict::ReplayStatus::Unsupported` | `Unsupported` |
| `strict::ReplayStatus::Unknown` | `BudgetExhausted` |
| `payload_verification::Verdict::proved` | `Proved` |
| `payload_verification::Verdict::disproved` | `Disproved` |
| `payload_verification::Verdict::unknown` | `Unsupported` |
| `AnalysisStatus::Complete` | `Sampled` (facts are evidence, not a discharged obligation) |
| `AnalysisStatus::Partial` | `BudgetExhausted` |
| `AnalysisStatus::Unknown` | `Unsupported` |
| `AnalysisStatus::Error` | `Malformed` |
| `Truth::Satisfied` | `Sampled` |
| `Truth::Violated` | `Disproved` |
| `Truth::Unknown` | `Unsupported` |
| `SynthesisStatus::Found` | `Sampled` (a candidate) |
| `SynthesisStatus::Exhausted` | `BudgetExhausted` |
| `SynthesisStatus::Unknown` | `Unsupported` |
| `SynthesisStatus::Error` | `Malformed` |

The six named situations, from `Discharge`:

| Situation | Outcome |
| --- | --- |
| obligation discharged here | `Proved` |
| counterexample found | `Disproved` |
| **missing solver** | `Unsupported` |
| **solver timeout / budget exhausted** | `BudgetExhausted` |
| **sampled check** | `Sampled` |
| **trusted native hook** | `Trusted` (needs the recorded decision) |
| **truncated certificate** | `Malformed` |

`-Wswitch` on these switches makes a new enumerator a compile-time warning, and
`bundle_replay_test.cpp` enumerates every value of every input enumeration, one
case per value, and asserts that no analysis/truth/synthesis/native-unknown
status maps to `Proved`.

## 22.5 Offline replay: what it guarantees and what it does not

`bundle::replay_bundle(text)` takes only the bundle text. It does not run a
stage runner, a facet, an SMT solver or a network call.

It re-audits, in this order: protocol/version, obligation and kind, domain
equality, the evidence digest, the certificate's binding to the *declared
semantics* of the artifacts the stage names, the witness's canonical form, the
variable widths and declared variables, and finally re-executes the witness:

* a domain within 20 bits over at most 4 variables is enumerated exhaustively
  (identical bound to `strict::kMaxDomainBits`, so a bundle cannot narrow the
  domain the executor used);
* a wider domain uses the recorded modular affine or polynomial checker.
  Equal coefficients suffice for a proof. A mismatch requires a concrete
  counterexample; agreeing probes leave the claim unsupported;
* anything else is `budget-exhausted` or `unsupported`.

**Guarantees.** For a term obligation whose witness replays as equal on every
input of the declared domain, replay reports `Proved`; a differing value or
a trap under a totality obligation is a refutation (`Disproved`). An undefined
witness does not authorize the stage. A structural defect is `Malformed`.

**Non-guarantees.**

* It cannot re-prove a `sampled` claim. A single execution is not an obligation;
  the outcome stays `Sampled` and nothing may depend on it.
* It cannot re-prove a `trusted` claim. A hook is outside the checker; the
  outcome stays `Trusted` and is honoured only when the bundle records the
  decision.
* It does not re-run the producer. If the witness is absent, replay reports
  `Malformed`; it never reconstructs a witness.
* It does not establish that a stage's runner computed what it claimed to
  compute. It establishes that the *recorded artifact* follows from the
  recorded inputs under the recorded witness.
* A timeout, an exceeded enumeration budget or an unsupported fragment is
  `BudgetExhausted`/`Unsupported`. Neither is ever `Proved`.
* `--no-reexec` (structural only) reports `Unsupported` for every obligation
  and never claims a proof.

## 22.6 Invalidation

`bundle::invalidate_bundle(bundle, edits)` recomputes `content_hash` and
`provenance` in execution order. Since a seal is
`producer + type + payload + (name, provenance) of every input`, an edited
artifact gets a new seal and every descendant's seal changes because its input
provenance changed. The result is the exact transitive closure:

* `invalidated` — the edited artifacts and every artifact whose seal changed;
* `unchanged` — artifacts whose payload and entire ancestry are identical;
* `unknown` — edits naming an artifact the bundle does not contain (reported,
  never invented);
* `stale_stages` — stages whose output is invalidated.

An invalidated artifact is **never** reported as verified: its `after` outcome
becomes `unsupported` and `authorized_after` is `false`, because the recorded
evidence no longer applies to the bytes on disk. An edit that reproduces the
recorded payload is not an edit and invalidates nothing. An edit that changes an
artifact's *type* is refused (`bundle.type-change`): that is a different
artifact, not a new version of this one.

## 22.7 The CLI

```
dynamo-bundle export      --fixture PATH [--json] [--producer NAME] [--pipeline NAME]
dynamo-bundle verify      BUNDLE [--json]
dynamo-bundle replay      BUNDLE [--json] [--no-reexec] [--no-trust]
dynamo-bundle invalidate  BUNDLE --edit NAME=PATH [--edit ...] [--json]
```

Stdout is deterministic (no timestamps, sorted fields when `--json`); refusals
go to stderr with their stable code. Exit codes:

| Code | Meaning |
| --- | --- |
| 0 | verified / fully re-proved / nothing invalidated |
| 1 | refusal (malformed bundle, bad usage, unreadable file) |
| 2 | artifacts were invalidated (re-run required) |
| 3 | the bundle is valid but not every obligation re-derived as `proved` |

`export` writes and syncs a unique private file in the destination directory
before renaming it. Readers see complete versions, and concurrent writers
commit in rename order. A handled failure removes its own private file; a
terminated process can leave a private file, and it does not prevent retry.
`export --fixture` runs the built-in
demonstration pipeline (ingest → certify → rewrite → certify2 → rewrite2) so the
tool is exercisable without a project; it is a **demo run**, clearly labelled,
not an engine. The project driver exports real strict-run bundles through the
library API.

## 22.8 Refusal catalogue

Generated from `bundle::refusal_catalog()`; the function is the authority.

| Code | Meaning |
| --- | --- |
| `bundle.empty` | the bundle is empty |
| `bundle.too-large` | bundle, artifact, input or stage count over the bound |
| `bundle.too-deep` | JSON nesting deeper than the parser bound |
| `bundle.malformed-json` | unparseable or truncated JSON |
| `bundle.not-object` | the top-level value is not a JSON object |
| `bundle.duplicate-key` | an object repeats a key |
| `bundle.missing-field` | a required field is absent or mistyped |
| `bundle.field-type` | a field has the wrong JSON type |
| `bundle.missing-producer` | no non-empty producer name |
| `bundle.unknown-protocol` | unrecognized bundle protocol |
| `bundle.unsupported-version` | bundle version does not match the protocol |
| `bundle.not-canonical` | bytes differ from the canonical encoding (key order, array order, whitespace or number formatting) |
| `bundle.duplicate-artifact` | two artifacts share a name |
| `bundle.duplicate-artifact-id` | two artifacts share an id |
| `bundle.duplicate-stage` | two stages share an id |
| `bundle.duplicate-input` | two original inputs share a name |
| `bundle.duplicate-trust` | one subject carries two trust decisions |
| `bundle.duplicate-dependency` | an artifact lists one dependency twice |
| `bundle.id-mismatch` | an artifact id does not recompute from (name,type,payload) |
| `bundle.hash-mismatch` | a content hash does not recompute |
| `bundle.provenance-mismatch` | a provenance seal does not recompute |
| `bundle.dangling-input` | a dependency or reference names something absent |
| `bundle.unknown-outcome` | an outcome spelling is not one of the seven |
| `bundle.unauthorized-claim` | an artifact is authorized under a non-proving outcome |
| `bundle.untrusted-claim` | a `trusted` claim has no recorded trust decision |
| `bundle.trust-refused` | a trust decision is not `accepted` |
| `bundle.unknown-trust-subject` | a trust decision names no stage or artifact |
| `bundle.summary-mismatch` | the summary disagrees with the artifacts it counts |
| `bundle.outcome-mismatch` | an artifact's outcome disagrees with its stage's |
| `bundle.stage-graph` | order, stages and artifacts do not describe one graph |
| `bundle.obligation-mismatch` | a stage's source/target do not match its obligation |
| `bundle.evidence-format` | a recorded certificate is missing or structurally invalid |
| `bundle.evidence-mismatch` | a recorded evidence digest does not recompute |
| `bundle.run-refused` | export: the strict run did not complete |
| `bundle.no-artifacts` | export: the run published nothing |
| `bundle.artifact-inconsistent` | export: an artifact fails its own recomputation |
| `bundle.unauthorized-artifact` | export: a proof-required artifact was never authorized |
| `bundle.empty-edit` | invalidate: an edit names no artifact |
| `bundle.empty-payload` | invalidate: an edit carries an empty payload |
| `bundle.type-change` | invalidate: an edit changes an artifact's type |
| `bundle.hash-collision` | invalidate: an edited artifact kept its seal |

## 22.9 Evidence

```
cd cornerstone/Dynamo
c++ -std=c++20 -O1 -Wall -Wextra -I host/include \
    host/tests/bundle_replay_test.cpp -o <tmp>/bundle && <tmp>/bundle
PASS=90 FAIL=0

c++ -std=c++20 -O1 -Wall -Wextra -I host/include \
    host/src/bundle_tool.cpp -o <tmp>/dynamo-bundle
<tmp>/dynamo-bundle export --fixture <tmp>/b1.json
<tmp>/dynamo-bundle verify <tmp>/b1.json
<tmp>/dynamo-bundle replay <tmp>/b1.json      # exit 0, FULLY-PROVED (2/2)
python3 host/tests/bundle_cli.py <tmp>/dynamo-bundle
PASS=34 FAIL=0
```

## 22.10 Limits

* A bundle records one `strict::StrictRun`. A run that did not complete is
  refused (`bundle.run-refused`); a partial run is not a bundle.
* Evidence schemes are the three the pipeline implements
  (`exhaustive-bitvector`, `modular-affine-v1`, `modular-polynomial-v1`) plus the
  native body equivalence. A new scheme is `Unsupported` until this module
  learns it — never silently `Proved`.
* Offline replay is bounded (20 domain bits, 4 variables, 2^20 assignments). A
  larger obligation needs a symbolic scheme recorded in its certificate.
* The 64-bit digest can collide in principle; the audit detects and refuses a
  collision rather than relying on improbability.
* `export --run` (importing an externally recorded run transcript) is not
  implemented; see §22.7.
* A bundle is **not signed**. It establishes internal consistency and
  re-derivability, not authorship: anyone can build a bundle whose witnesses
  replay. Authenticity needs a signature or a trusted transport, neither of
  which this module provides.
* The native-body export path (`x86-64-sysv-u32-equivalence`, no certificate)
  is implemented and replays through `payload_verification`, but no fixture in
  this round produces native artifacts, so that path is compiled, not tested.
