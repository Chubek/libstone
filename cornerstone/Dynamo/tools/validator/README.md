# dynamo-validate — the Dynamo contract validator

A standalone C++ executable that validates Dynamo data-plane contract
documents against their JSON Schemas, built directly on
[third_party/valijson](../../../../third_party/valijson) (header-only) with the
system jsoncpp parser. It implements the "contracts are validated" invariant
(cornerstone/Dynamo/AGENTS.md §7.4): unknown keys, missing constraints and
ambiguous pairings are errors.

**Status: implemented (Phase 2).** The validator validates *documents* only.
It never executes IRs, facet scripts or example semantics.

## Interface

```
dynamo-validate <document.json> <schema.json>
    Validate one JSON document against one JSON Schema.

dynamo-validate --project <project-dir>
    Validate every JSON contract in <project-dir>/contracts/ against its
    governing *.schema.json. Intended to be invoked by `dynamo check`.
```

Options:

| Option | Effect |
| --- | --- |
| `--no-strict-schema` | Skip the schema-strictness audit (see below). |
| `--help` | Print usage. |

Exit codes:

| Code | Meaning |
| --- | --- |
| `0` | Every document validated successfully. |
| `1` | At least one document failed validation (diagnostics printed). |
| `2` | Operational error: usage, I/O, malformed JSON (document *or* schema), schema-load failure, schema-strictness audit failure, missing or ambiguous schema pairing. |

Both files are parsed with jsoncpp in strict mode (`failIfExtra`,
`rejectDupKeys`, no comments), so a malformed document is an error, never a
silent pass.

Valijson's numeric minimum and maximum comparisons use double precision.
Bounds on large integers can therefore round near 64-bit limits; schema
validation alone must not be used to enforce exact 64-bit integer ranges.
Dynamo's host parsers perform their own exact range checks.

## Schema-strictness audit

Valijson honours `additionalProperties: false`, but only if the schema author
wrote it. By default (`--strict-schema`, the absence of
`--no-strict-schema`), the validator audits the schema before validating and
rejects any schema in which an object subschema declares `properties` without
`"additionalProperties": false`. A permissive schema therefore fails loudly at
load time instead of silently letting unknown keys through.

## Project mode: pairing rule

In `--project <dir>` mode the validator looks at `<dir>/contracts/` and:

1. treats `<name>.schema.json` as a schema and any other `<x>.json` as a
   document (contracts are named `<purpose>.<format>`; schemas end in
   `.schema.json`, per AGENTS.md §2);
2. pairs each document with the schema whose stem is equal to the document's
   stem (`constants.json` → `constants.schema.json`) or a unique dotted
   prefix of it (`program.before.json` and `program.after.json` are both
   governed by `program.schema.json`);
3. errors if a document has no governing schema, if it matches more than one
   schema (ambiguous), or if a schema governs no document;
4. lists non-JSON contracts (`*.yaml`, `*.csv`, `*.sexp`, `*.scm`, `*.smt2`,
   …) as `skipped`: they are validated from their canonical JSON views by the
   Dynamo gate script ([../gates/dynamo-gates.sh](../gates/dynamo-gates.sh))
   or by the facet layer, per docs/04 §4.7.

## Building

```
tools/validator/build.sh            # default output under /mnt/warble/tempdir/opencode
tools/validator/build.sh <path>     # explicit output binary
```

The build script tries `$CXX`, then `c++`, `g++`, `clang++`. The only linked
library is jsoncpp; valijson is header-only. Dynamo is deliberately **not**
part of the aggregate CMake build (AGENTS.md §8: no CMake target before a
driver and a test suite exist); this script is the build path until then.

## Tests

```
tools/validator/tests/run-tests.sh [path-to-binary]
```

The suite covers: a valid document passes; an unknown key fails and is named
in the diagnostic; a missing required field fails; malformed JSON (document
and schema) is an operational error; a missing schema file is an error; a
permissive schema is rejected by the strictness audit (and demonstrably
accepts unknown keys when the audit is disabled); type mismatches fail;
project-mode pairing works for exact and dotted-prefix stems, and an unpaired
contract is an error.

## Relationship to the rest of Dynamo

- `dynamo check` validates the manifest with this executable and invokes
  `dynamo-validate --project <dir>` as its data-plane step.
- The validation-gate script [../gates/dynamo-gates.sh](../gates/dynamo-gates.sh)
  extends coverage to YAML and CSV contracts (canonical JSON view + Valijson)
  and the other §8 checks.
- Non-JSON contracts stay governed by their schemas; nothing bypasses
  validation, it just enters through a conversion step (docs/04 §4.1, §4.7).
