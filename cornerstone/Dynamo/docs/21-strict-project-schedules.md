# 21 — Strict project schedules through the public driver

Protocols: `dynamo.pipeline-strict/v1` (schedule), `dynamo.strict-program/v1`
(scalar programs), `dynamo.pipeline-replay/v2`
(model-bound certificates) and `dynamo.facet-execution/v2` (the execution
report). Status: **implemented** by `driver/dynamo` and
`host/src/execute_project_tool.cpp`; worked example in
[`examples/14-strict-schedule`](../examples/14-strict-schedule); regression in
`host/tests/strict_driver_cli.py`.

Authority chain:

1. `host/include/dynamo/pipeline.hpp` (`namespace a10::strict`) owns the
   document parser, the graph/typing/proof validator and the executor. This
   document does not restate those rules; it says how the *driver* rides on
   them.
2. This document owns the driver's adapter catalogue, the precedence rule, the
   v2 report shape and what replay does and does not re-check.
3. `examples/14-strict-schedule/contracts/schedule.schema.json` is the closed
   JSON Schema of a schedule document.

Nothing here makes a bounded replay a proof, or a producer's `verified` flag a
discharge.

---

## 1. What a strict schedule is

A strict schedule is a project data-plane document in
`dynamo.pipeline-strict/v1`. It declares typed stages (`id`, `facet`, `needs`,
`produces`, `input_types`, `output_types`, optional `certificate`,
`obligation`, `proof_required`), the obligations those stages discharge, and —
an addition this driver layer owns — one `adapter` per stage plus an optional
closed `params` object naming what that adapter should do.

The document is authoritative. The driver never recognises a stage by its id or
by the shape of a known example: it dispatches on `facet`-independent
`adapter` names, and all of its inputs come from the document, the project's
declared semantic model and the project's declared contracts.

```json
{
  "protocol": "dynamo.pipeline-strict/v1",
  "version": "1.0.0",
  "name": "add-zero-8",
  "stages": [
    { "id": "ingest", "facet": "ingest", "adapter": "ingest.model",
      "needs": [], "produces": ["source"],
      "input_types": {}, "output_types": { "source": "program" },
      "params": { "operation": "add", "bind": { "a": "x", "b": "0" } } },
    { "id": "transform", "facet": "transform", "adapter": "transform.rewrite",
      "needs": ["source"], "produces": ["target"],
      "input_types": { "source": "program" },
      "output_types": { "target": "program" },
      "params": { "from": "source" } },
    { "id": "certify", "facet": "proof", "adapter": "certify.equivalence-claim",
      "needs": ["source", "target"], "produces": ["certificate"],
      "input_types": { "source": "program", "target": "program" },
      "output_types": { "certificate": "certificate" },
      "params": { "obligation": "ob-equiv", "target": "target" } },
    { "id": "authorize", "facet": "rewrite", "adapter": "authorize.replay",
      "needs": ["source", "target", "certificate"], "produces": ["accepted"],
      "input_types": { "source": "program", "target": "program",
                       "certificate": "certificate" },
      "output_types": { "accepted": "program" },
      "certificate": "certificate", "obligation": "ob-equiv",
      "params": { "from": "target" } }
  ],
  "obligations": [
    { "id": "ob-equiv", "kind": "equivalence", "source": "source",
      "target": "accepted", "width": 8, "variables": ["x"] }
  ]
}
```

### 1.1 Adapters

| Adapter | Required params | Engine | Publishes |
| --- | --- | --- | --- |
| `ingest.model` | `operation`; `bind` | `a02::ingest_semantic_model` + `a14::program_from_semantics` (the operation's **declared** semantics with the bound operands) | `dynamo.strict-program/v1` |
| `ingest.operation` | `operation`; `bind` | same model ingestion, with the exact canonical operation application validated by `strict::derive_operation_semantics` | `program` containing `dynamo.strict-operation/v1` |
| `analyze.abstract` | `lattice` (`Constant`, `Interval` or `KnownBits`); optional `from` | `a04::analyze` on the consumed scalar term, with free inputs initialized to Top | `facts` containing `dynamo.strict-facts/v1` |
| `transform.rewrite` | `from` (default: the single program input) | `a05::apply` over the project's `dynamo.rewrites/v1` rules, to a bounded fixpoint; only an equivalence the engine itself re-checks is adopted | `dynamo.strict-program/v1` with `steps` |
| `transform.synthesis` | optional `from` | `a07::synthesize_ext` with the project's `dynamo.synthesis/v1` grammar and candidate verifier; the contract's term, width and free variables must match the input | `proposal` containing the candidate term and search evidence |
| `transform.lowering` | `to` (target model name); optional `from` | `a09::verify_lowering` on the selected correspondence, then `a14::program_from_semantics` to instantiate the actual target application | `proposal` containing `dynamo.strict-operation/v1` |
| `certify.equivalence-claim` | `obligation`, `target` | builds a `dynamo.pipeline-replay/v2` certificate whose terms come from the actual source and proposal payloads | `certificate` |
| `authorize.replay` | `from` | republishes the proposal verbatim as `program` only after executor-side replay over the declared domain | the authorized program's payload |

`certify.equivalence-claim` proves nothing. Its `verdict` field is a producer
claim; `a10::strict::auth::replay` re-executes the witness and never reads it.
The only discharge is `authorize.replay`'s executor-side replay.
The extended synthesis engine's non-reflexive adoption depends on its trusted
verifier; checking its synthesis certificate metadata does not independently
prove equivalence. In a strict schedule the proposal remains quarantined until
the separate authorization replay succeeds.

The driver validates exact typed adapter edges before dispatch. Only the claim
and authorization adapters can consume a `proposal`; this also applies to the
legacy example 14 rewrite edge labeled `program`. The proposal must name the
same source that the obligation checks, and authorization must consume the
certificate constructed for that proposal. Proposals are visible in the report
with `quarantined: true` and no proof authority.

Lowering proposes one pure application with a matching operand and result
signature under a declared mapping. It requires the
`scalar-operation-equivalence` obligation on a `lowering` authorization stage.
Replay derives both terms from the canonical model declarations and typed
operand bindings in the exact source and target payloads. Application payloads
carry no separately claimed semantics. The C++ executor's native-body replay
is a separate surface.

Parameters are closed per adapter. `from` defaults to the sole declared input
on the analysis and transform adapters. Rewrite also accepts `max_steps`.

## 2. Precedence and discovery

`dynamo execute` chooses its path in this order:

| Order | Source | Behaviour |
| --- | --- | --- |
| 1 | `--replay REPORT` | Re-check the recorded report. No project, no engines, no discovery. Exclusive with `--schedule` and `--strict`. |
| 2 | `--schedule FILE` | Execute exactly that document. |
| 3 | `--strict` | **Legacy** single-certificate path (`dynamo execute --strict`), unchanged. |
| 4 | declared | The project's data-plane documents (`data_plane.documents` glob) are scanned for `"protocol": "dynamo.pipeline-strict/v1"`. Exactly one is used. |
| 5 | legacy | No strict schedule anywhere: the unchanged `dynamo.pipeline/v1` / contract-derived path and the `dynamo.facet-execution/v1` report. |

Ambiguity is refused, never resolved silently: if two or more strict documents
are declared and no `--schedule` was given, the driver refuses with
`the project declares N strict schedules (...); refusing to choose one`.

## 3. Validation before execution

Nothing runs until **all** of the following pass. Every failure is a structured
diagnostic in the report and on stderr; the exit status is non-zero.

1. **Readable and well-formed.** Missing or unreadable file, malformed JSON,
   duplicate `--schedule`; direct reads are bounded to 1 MiB for schedules and
   16 MiB for reports, with at most 64 nested JSON containers.
2. **Schema surface.** The driver rejects unknown keys at the document, stage
   and obligation level, so it cannot silently accept a key that the closed
   JSON Schema rejects. `dynamo check` additionally validates the document with
   `dynamo-validate` against `contracts/schedule.schema.json`.
3. **Protocol and version.** `dynamo.pipeline-strict/v1` and a semantic version
   whose major/minor match `1.0` (`a10::strict` parses the version strictly; a
   trailing-garbage version is refused).
4. **Graph shape.** Duplicate stage ids, empty stage ids, a stage without
   outputs, a stage that needs and produces the same artifact, and duplicate
   inputs or outputs are refused.
5. **Typing.** `input_types` must cover exactly `needs`, `output_types` exactly
   `produces`; both sides of every edge must agree on the artifact type.
6. **Precedence / order / cycles.** The graph must be acyclic and the
   topological order must place every producer before its consumer, including
   the certificate producer before the stage it authorizes.
7. **Duplicate producers.** Two stages publishing one artifact are refused
   (provenance would not be deterministic).
8. **Undeclared outputs.** A stage that produces an artifact it did not declare,
   or fails to produce one it did, is refused at run time; the declaration is
   checked against `output_types` statically.
9. **Unsatisfied dependencies.** A consumer naming an artifact no stage produces
   is refused.
10. **Proof contract.** A `rewrite`/`lowering`/`synthesis` stage is always
    proof-required, must name an obligation and a certificate artifact; the
    obligation must be declared, produced, consumed as its source, published as
    its single target, and claimed by exactly one stage.
11. **Missing adapters/engines.** Every stage must name a known adapter; its
    params must be the closed set that adapter accepts; and the engine must be
    available: a canonical model with the named operation and every operand
    bound (`ingest.model`), a parseable `dynamo.rewrites/v1` rule set
    (`transform.rewrite`), a declared, well-formed and replayable obligation
    (`certify.equivalence-claim`, `authorize.replay`).

## 4. The report: `dynamo.facet-execution/v2`

One deterministic JSON object on stdout. Key order is fixed, artifacts are
sorted by id, stages follow the dependency order, and a trailing `digest` is a
stable 64-bit checksum over everything before it. The digest detects alteration;
it is not a signature and authenticates nothing.

```json
{
  "protocol": "dynamo.facet-execution/v2",
  "mode": "strict-schedule",
  "ok": true,
  "project": "addzero",
  "root": "/abs/path/examples/14-strict-schedule",
  "schedule": { "path": "/abs/.../contracts/schedule.json",
                "protocol": "dynamo.pipeline-strict/v1", "version": "1.0.0",
                "name": "add-zero-8", "stable_id": 123,
                "order": ["ingest", "transform", "certify", "authorize"] },
  "stages": [
    { "id": "authorize", "facet": "rewrite", "adapter": "authorize.replay",
      "order": 3, "needs": ["source", "target", "certificate"],
      "produces": ["accepted"],
      "inputs":  [ { "name": "source", "artifact": "source", "type": "program",
                     "content_hash": 1, "provenance": 2 } ],
      "outputs": [ { "id": "accepted", "type": "program",
                     "content_hash": 3, "provenance": 4,
                     "proof_authorized": true } ],
      "certificate": { "artifact": "certificate", "content_hash": 5,
                       "provenance": 6 },
      "obligation": { "id": "ob-equiv", "kind": "equivalence",
                      "source": "source", "target": "accepted",
                      "width": 8, "variables": ["x"] },
      "evidence": { "scheme": "exhaustive-bitvector", "domain": "w8:x,",
                    "authorized": true,
                    "detail": "authorized: replayed over all 256 inputs of w8:x,",
                    "replayable": true },
      "verdict": "proved",
      "producer": { "stage": "authorize",
                    "engine": "a10::strict::auth::replay (executor-side discharge)" } }
  ],
  "artifacts": [
    { "id": "accepted", "type": "program", "producer": "authorize",
      "content_hash": 3, "provenance": 4,
      "proof_required": true, "proof_authorized": true, "verified_flag": false,
      "inputs": [ { "name": "@certificate", "provenance": 6 },
                  { "name": "source", "provenance": 2 },
                  { "name": "target", "provenance": 8 } ],
      "payload": "{\"protocol\":\"dynamo.strict-program/v1\", ...}",
      "semantics": "(Var 8 \"x\")" }
  ],
  "obligations": [ { "id": "ob-equiv", "kind": "equivalence", "source": "source",
                     "target": "accepted", "width": 8, "variables": ["x"],
                     "domain": "w8:x," } ],
  "diagnostics": [ "stage authorize authorized: replayed over all 256 inputs of w8:x," ],
  "digest": "..."
}
```

Per-stage `verdict` is one of:

| Verdict | Meaning |
| --- | --- |
| `proved` | A proof-required stage whose obligation the executor replayed successfully; it published its target. |
| `not-required` | The stage published everything it declared and declares no obligation. Its payload was produced, not proved. |
| `refused` | The first stage the executor refused. It published **nothing**: `outputs` is empty and no artifact names it as producer. |
| `not-run` | A stage after the refusal. Nothing ran. |

A refused execution prints the same shape with `"ok": false`, the stages that
did run, and the refusal diagnostics. A document refused *before* execution
prints `stages: []`, `artifacts: []` and every reason.

`verified_flag` is the producer's own claim, recorded for completeness and never
consulted for authorization.

New reports record the exact schedule document and the canonical model used
for bound replay. Certificates bind the source's exact identity, producer and
payload and the target's exact publishing stage, type and payload under the
pure, total bit-vector scope with no assumptions. A successful report embeds a
`dynamo.certificate-bundle/v2` in its `bundle` string for standalone replay.
The bundle includes the schedule and resolved canonical model; it does not
snapshot every project contract or rerun the project.

Extract the bundle without adding a trailing newline, then replay it offline:

```sh
jq -j '.bundle' report.json > report.bundle.json
dynamo-bundle replay report.bundle.json --json
```

## 5. Replay: `dynamo execute --replay REPORT`

`dynamo.facet-execution-replay/v1` on stdout; exit 0 only when the report is
faithful.

**Re-derived (checked):**

- protocol, mode and the trailing digest over the recorded bytes;
- for every artifact, `content_hash = H(type, payload)` and
  `provenance = H(producer, type, payload, sorted inputs)` recomputed from the
  record — so an edited payload, input list or seal is refused;
- duplicate artifact ids, duplicate stage ids, missing artifacts, missing
  obligations;
- the dependency graph: every `needs` names an artifact some stage publishes,
  exactly one stage publishes each artifact, the recorded order is a valid
  topological order, every stage input names a recorded artifact **at its
  recorded seal**, and that edge appears in the provenance of the artifact the
  stage published;
- the certificate edge: the certificate artifact exists, is typed
  `certificate`, and appears in the published artifact's provenance as
  `@certificate`;
- for newly recorded schedules: the adapter topology and artifact types,
  including the quarantine edges; for successful bound runs, the embedded
  bundle and its agreement with the recorded artifacts;
- for every stage with an obligation: the obligation is re-read from the
  report, both sides are re-read from the **recorded payloads' declared
  semantics**, and `a10::strict::auth::replay` is re-executed over the declared
  domain. The recorded `proved` verdict is accepted only if that replay
  verifies. A stage recorded as `proved` without an obligation is refused.

**Merely re-read (not re-derived):** the payloads of non-proof stages. Replay
does not run ingest, the rewrite engine, analysis or synthesis; it therefore
cannot re-derive those bytes, only prove they are the ones the seals cover. A
forger who rewrites a non-proof payload *and* recomputes every dependent seal
produces a different, self-consistent record; only the proof obligations, which
are re-executed, cannot be forged that way. This is the honest boundary: replay
is independent re-checking of obligations, not re-execution of the pipeline.

Replay also reports `execution_ok` (the recorded `ok`) so a truthful refusal
report can itself be replayed: it verifies that the refused stage published
nothing and that no recorded `proved` stage fails to re-derive.

## 6. Refusal catalogue

| Situation | Diagnostic (abridged) | Published |
| --- | --- | --- |
| File missing/unreadable | `cannot read schedule '...'` | nothing |
| Malformed JSON | `malformed schedule JSON: ...` | nothing |
| Unknown key | `stage 'x': unknown key 'y'` | nothing |
| Wrong protocol | `unsupported pipeline protocol '...' (expected dynamo.pipeline-strict/v1)` | nothing |
| Wrong version | `unsupported pipeline version '2.0.0'` | nothing |
| No adapter | `stage 'x': no 'adapter'` | nothing |
| Unknown adapter | `unknown adapter 'foo'` | nothing |
| Missing engine | `stage 'x' (ingest.model): model 'm' declares no operation 'op'` | nothing |
| Ambiguous declaration | `the project declares 2 strict schedules (...)` | nothing |
| Unsatisfied dependency | `stage 'x' needs 'y' which no stage produces` | nothing |
| Duplicate producer | `artifact 'y' has multiple producers (...)` | nothing |
| Cycle / wrong order | `pipeline contains a dependency cycle; refused` | nothing |
| Type mismatch | `artifact 'y' is produced as type 'program' but consumed as type 'facts'` | nothing |
| Dropped certificate input | `certificate 'c' is not a declared input` | nothing |
| Domain vs payload width | `artifact semantics width (8->8) does not match obligation ... domain width 16` | earlier stages only |
| False/unrelated certificate | `transformation NOT authorized: certificate ... rejected (...)` | earlier stages only |
| Unprovable rewrite | `no declared rule applied; refusing to publish a transformation that did not happen` | earlier stages only |
| Stage produced undeclared output | `stage 'x' produced undeclared artifact 'z'` | earlier stages only |
| Missing declared output | `stage 'x' did not produce declared artifact 'y'` | earlier stages only |
| Tampered input provenance | `input 'y' failed provenance recomputation (tampered or injected artifact)` | earlier stages only |
| Consuming an unauthorized transformation | `input 'y' is a transformation that was never proof-authorized` | earlier stages only |
| Altered report (replay) | `artifact 'x' fails content-hash/provenance recomputation` | n/a (no execution) |
| Altered edge (replay) | `input 'y' records provenance P but artifact 'x' is sealed at Q` | n/a |
| Altered domain (replay) | `certificate domain 'w8:x,' does not exactly cover the obligation domain 'w16:x,'` | n/a |
| Altered certificate (replay) | `report digest does not match its own contents` / `certificate ... rejected` | n/a |
| Altered verdict (replay) | `stage 'x' is recorded as proved but declares no obligation` | n/a |
| Incomplete report (replay) | `obligation 'ob' which the report does not declare` | n/a |

## 7. Commands

```sh
cd cornerstone/Dynamo

python3 driver/dynamo check examples/14-strict-schedule
python3 driver/dynamo execute examples/14-strict-schedule > report.json
python3 driver/dynamo execute --replay report.json
python3 driver/dynamo execute examples/14-strict-schedule \
        --schedule examples/14-strict-schedule/contracts/schedule.json

# the regression (needs the dynamo-execute-project binary)
python3 host/tests/strict_driver_cli.py driver/dynamo \
        BUILD/dynamo-execute-project examples/14-strict-schedule
```

`DYNAMO_EXECUTE_BINARY` points the driver at a `dynamo-execute-project`
outside its own directory. `dynamo-execute-project --root DIR [--schedule FILE]`
is the same surface at the tool level; `--replay FILE` needs no `--root`.

## 8. Limits

- Replay is the bounded bit-vector replay of `pipeline.hpp`: 20 bits and 4
  variables for exhaustive replay, plus the affine/polynomial schemes for wider
  terms. It is not an SMT proof and says nothing about effectful operations.
- Synthesis and analysis accept pure scalar terms. Lowering handles pure scalar
  operation applications only; effectful operations, general programs and
  arbitrary representation changes are outside this adapter's scope.
- A transformation is only adopted when `a05` can re-check its equivalence
  itself; a rule the engine cannot prove is refused, not recorded as `unknown`.
- The schedule's `stable_id` and the report's `digest` are deterministic 64-bit
  fingerprints, not cryptographic hashes.
