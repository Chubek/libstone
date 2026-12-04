# Glossary

Terms shared with the rest of libstone. Where a word already has a meaning in
another Pebble, Dynamo uses that meaning.

| Term | Meaning in Dynamo |
| --- | --- |
| **Pebble** | A top-level libstone subsystem; the root directories ending in `stone`. See [MANIFEST.yaml](../../../MANIFEST.yaml). |
| **Creed** | A Pebble's governing commitment — the invariant it will not trade away for convenience, recorded as a `principle` tag in the manifest. |
| **Control plane** | The IR: its shape, operations and semantics, written as CCAMR Lua facet scripts plus a `Dynamo.toml` declaration. |
| **Data plane** | The contracts that drive what is done with an IR. |
| **Contract** | A schema-governed document: JSON, YAML, CSV, S-expression or SQLite. |
| **Semantic facet** | A named view of an IR's behaviour: analysis, rewrite, proof or synthesis. |
| **Facet profile** | One facet applied to one IR, with its script, contracts and Pebble bindings. |
| **Semantic hint** | A type term registered with `typing.NewTerm`; carried by CCAMR, not judged unless invoked. |
| **Directive** | A non-executable `{!Name#target:(params)}` annotation that survives AST serialisation. |
| **Homoiconic data** | Contract data that is also a program; `third_party/S7` evaluates it. |
| **C11 ABI header** | The declaration of an IR's principal functions, with no required implementation. |
| **IR kind** | `linear`, `tree`, `graphical`, `stack_vm`, `register_vm`, or a custom CCAMR-defined profile. |
| **Obligation** | A proof-carrying contract with a verdict and a named checker. |
| **Verdict** | `proved`, `disproved`, `unknown`, or `trusted assumption`. |
| **Adapter** | The thin translation layer between Dynamo contracts and a Pebble's API. |
| **Trust level** | `verified`, `checked`, or `external`, recorded per binding. |
| **Provenance** | `authored`, `solver`, `llm`, `measured`, or `external`, recorded per contract. |
| **Profile** (Mahak) | A named history of benchmark sessions; Dynamo's is `dynamo`. |
| **Suite** (Mahak) | A strict JSON manifest of targets, benchmarks, oracles and metrics. |
| **ASIR** | Architecture Semantic IR in `cornerstone/Archon`; the precedent for Dynamo's normalised control-plane model. |
| **PCC** | Proof-carrying code, implemented in `novostone/PCC`. |
| **`ldynamo`** | The planned default-loaded host library for Dynamo projects. |
