# 4. Contracts and the data plane

Contracts are the data plane. A contract is a document that binds an IR to its
end goal: a rewrite pattern, an analysis algorithm, a source of truth, a cost
table, a proof obligation, or a request to synthesise more data. The control
plane says what a transformation means; a contract says what to do about it.

## 4.1 Formats

| Format | Used for | Reader |
| --- | --- | --- |
| JSON | Canonical contract documents, reports, generated facts | `third_party/valijson` for validation |
| YAML | Human-authored pattern tables and binding registries | YAML reader, validated against a JSON Schema |
| CSV | Large fact tables, cost matrices, instruction tables | CSV reader, validated row-wise |
| S-expression | Rewrite patterns and homoiconic data | `third_party/sfsexp` |
| SQLite | Persistent fact stores and large analysis results | SQLite C API |
| TOML | `Dynamo.toml` project declaration | `third_party/tomlc99` |

JSON Schema is the normative validation language for the data plane. YAML,
CSV and JSON documents are checked against the schema for their contract kind;
an S-expression contract is converted to its canonical JSON view before
validation. `third_party/valijson` is the validation engine. Schemas reject
unknown keys, so a typo becomes a diagnostic rather than a silently ignored
field.

## 4.2 A schema and a contract

An illustrative contract schema for a constant-propagation fact table:

```json
{
  "$schema": "https://json-schema.org/draft/2020-12/schema",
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
that fails validation never reaches a facet.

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
