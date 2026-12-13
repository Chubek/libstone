# 4. Contracts and the data plane

> **Status.** The contract model below is the specification. The validator
> that enforces it is implemented (Phase 2): `dynamo-validate` under
> [../tools/validator/](../tools/validator/) validates JSON contracts with
> `third_party/valijson`, and [../tools/gates/dynamo-gates.sh](../tools/gates/dynamo-gates.sh)
> extends the checks to YAML and CSV contracts and the rest of the §8 gates.
> S-expression, Scheme and SMT-LIB2 contracts are still governed by the
> planned canonical-JSON-view step of the facet layer (§4.7); nothing in this
> revision has executed an example's semantics.

Contracts are the data plane. A contract is a document that binds an IR to its
end goal: a rewrite pattern, an analysis algorithm, a source of truth, a cost
table, a proof obligation, or a request to synthesise more data. The control
plane says what a transformation means; a contract says what to do about it.

## 4.1 Formats

| Format | Used for | Reader |
| --- | --- | --- |
| JSON | Canonical contract documents, reports, generated facts | `dynamo-validate` (valijson) for validation |
| YAML | Human-authored pattern tables and binding registries | YAML reader, validated against a JSON Schema from the canonical JSON view |
| CSV | Large fact tables, cost matrices, instruction tables | CSV reader, validated row-wise from the canonical JSON view |
| S-expression | Rewrite patterns and homoiconic data | `third_party/sfsexp` |
| SQLite | Persistent fact stores and large analysis results | SQLite C API |
| TOML | `Dynamo.toml` project declaration | `third_party/tomlc99` |

JSON Schema is the normative validation language for the data plane. YAML,
CSV and JSON documents are checked against the schema for their contract kind;
an S-expression contract is converted to its canonical JSON view before
validation. `third_party/valijson` is the validation engine: the checkout's
copy implements JSON Schema draft-07, so schemas declare
`http://json-schema.org/draft-07/schema#`. Schemas reject unknown keys, so a
typo becomes a diagnostic rather than a silently ignored field. The
validator's schema-strictness audit refuses a schema whose object levels omit
`"additionalProperties": false`, so a permissive schema fails loudly instead
of weakening a contract.

The standalone validator and legacy host accept JSON contracts up to 1 MiB,
64 nested containers, and 65,536 containers plus member or element separators.
They reject duplicate keys, trailing input, malformed UTF-8 and unpaired
Unicode escapes. The driver sends the validated snapshot's original text to
the host so checks on integer spelling do not depend on reserialization. The
host request envelope has a separate 16 MiB limit to account for source text
and JSON escaping. Individual readers also limit records and solver budgets.

Documents pair with schemas by name: a contract `X.<format>` is governed by
`X.schema.json`, or by the schema whose stem is a unique dotted prefix of
`X` (so `program.before.json` and `program.after.json` are both governed by
`program.schema.json`). A document with no governing schema, or with an
ambiguous pairing, is an error — see
[../tools/validator/README.md](../tools/validator/README.md).

## 4.2 A schema and a contract

An illustrative contract schema for a constant-propagation fact table:

```json
{
  "$schema": "http://json-schema.org/draft-07/schema#",
  "$id": "dynamo.contract.facts.v1",
  "title": "Analysis facts",
  "type": "object",
  "additionalProperties": false,
  "required": ["ir", "facet", "facts"],
  "properties": {
    "ir":     { "type": "string" },
    "facet":  { "type": "string", "enum": ["analysis", "rewrite", "proof", "synthesis"] },
    "facts":  {
      "type": "array",
      "items": {
        "type": "object",
        "additionalProperties": false,
        "required": ["value", "kind"],
        "properties": {
          "value": { "type": "string" },
          "kind":  { "type": "string", "enum": ["constant", "top", "bottom"] }
        }
      }
    },
    "provenance": {
      "type": "string",
      "enum": ["authored", "solver", "llm", "measured", "external"]
    }
  }
}
```

The matching contract, in [../examples/01-linear-3ac/contracts/](../examples/01-linear-3ac/contracts/),
declares the facts that the analysis profile is expected to hold. A contract
that fails validation never reaches a facet. In this revision every example
contract document has been validated against its schema with
`dynamo-validate` (JSON) or the canonical-JSON-view check in
[../tools/gates/dynamo-gates.sh](../tools/gates/dynamo-gates.sh) (YAML, CSV);
see §4.7 for what remains planned.

## 4.3 Where contracts come from

1. **Authored.** A specifier writes a pattern table, an algorithm description
   or a source-of-truth document by hand. This is the baseline.
2. **Solver-generated.** `headstone/SMTLIB2` emits SMT-LIB2 scripts that
   produce candidate patterns, invariants, schedules or programs. The result is
   untrusted data until it is converted into a contract and validated.
3. **LLM-proposed.** `third_party/openaipp` provides the OpenAI protocol for
   proposing contracts or documentation drafts. Its output crosses the same
   validation boundary as any other external data and must record
   `provenance: "llm"`.
4. **Measured.** `moonstone/mahak` sessions and `moonstone/prolific` profiles
   produce cost and event data. Measurements are contracts with
   `provenance: "measured"` and are never used to justify correctness.

An external hook — a solver, a model, a native plugin — cannot make an affected
proof report `proved`. Only a discharged obligation can.

## 4.4 Homoiconic data

Some contracts are both data and program. Dynamo mobilises `third_party/S7`,
an embeddable Scheme, for these cases; `third_party/sfsexp` reads the
S-expression form. A homoiconic contract might be a rewrite rule whose right-
hand side is itself an expression to be evaluated, or a pattern language whose
matcher is expressed in the same syntax as the patterns it matches.

Homoiconic contracts are validated like every other contract, and they are
evaluated in a bounded context: no unrestricted file, network or process access
is implied by being a program.

## 4.5 Identity and provenance

Contracts carry:

- a stable `$id` and version in the schema;
- `provenance` on the document;
- the IR name and IR kind they belong to;
- the facet that consumes them;
- a trust level recorded in
  [../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml).

Stable identifiers matter because generated IRs, verifiers and documentation
reference contracts rather than embedding their contents. A renamed contract
must not silently invalidate a generated database.

## 4.6 Validation rules

1. Every document names its schema.
2. Unknown keys, missing required fields and type mismatches are errors.
3. Patterns must declare their variables, preconditions and expected result.
4. A proof obligation records its verdict (`proved`, `disproved`, `unknown`,
   `trusted assumption`) and the solver or checker that produced it.
5. A synthesis candidate records the objective and the bound of the search.
6. Measured data records the session, the target and the environment digest.
7. No contract is adopted until it is validated, regardless of provenance.

## 4.7 Contract lifecycle

```
authored / solver / llm / measured
        |
        v
   canonical JSON view  --->  JSON Schema (valijson)
        |                          |
        |                    reject with diagnostic
        v
   validated contract  --->  facet dispatch  --->  derived facts / candidates
        |                                              |
        +------------------ feedback -------------------+
```

Derived facts become new contracts with their own provenance, so the next
project starts from an explicit set of known facts. Nothing in the cycle
upgrades `unknown` into a fact.

## 4.8 What the validator covers in this revision

| Contract kind | Validation path | State |
| --- | --- | --- |
| JSON documents and schemas | `dynamo-validate` (valijson, draft-07, strict-audited schemas) | Implemented; run over every example in Phase 2. |
| YAML documents | Canonical JSON view (libfyaml YAML 1.1/PyYAML-compatible scalar resolution, `schema` header removed) + Valijson against the same `*.schema.json` | Implemented in `tools/gates/dynamo-gates.sh`. |
| CSV documents | Canonical JSON view (typed rows) + Valijson | Implemented in `tools/gates/dynamo-gates.sh`. |
| S-expression / Scheme documents | Canonical JSON view produced by the facet layer (`third_party/sfsexp`, `third_party/S7`), then the same JSON Schema path | Planned (Phase 3 facet dispatch); the documents are labelled illustrative. |
| SMT-LIB2 scripts | Consumed by `headstone/SMTLIB2`; their results enter the data plane only as validated contracts | Planned; the scripts are labelled illustrative and have not been solved. |

The validator validates documents. It does not execute IRs, facet scripts or
example semantics, and a passing validation never upgrades an illustrative
example into executed output.
