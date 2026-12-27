# Advanced profiles, pipeline handoff, typed ASTs, and interoperability

The new services are opt-in. The C ABI and the old shiba driver remain
available; neither ShibaCore nor its adapters are native code generators.

## Capability and resource policy

A versioned manifest can require particular providers:

```yaml
schema_version: 1
provider_abi: 1
requires: [parser.tria, script.lua]
language: Example
extends: ShibaCore
policy:
  imports: false
  native: false
  external: false
  input_bytes: 1048576
  tree_nodes: 100000
  output_bytes: 8388608
syntax:
  parser: tria
  grammar: Example.tria
```

Omitting schema_version preserves the previous v1 manifest. Unknown versions
and provider capabilities are rejected. `shiba-front --capabilities` lists the
compiled features. `--restricted` disables the profile's script, import,
native and external-process permissions; this is a capability policy, **not an
OS sandbox**. Use trusted configuration and sandbox external code separately.
Resource policies can narrow inherited permissions and limits.

## Grammar composition

Tria modules can import named grammar modules and explicitly override rules.
For example:

```yaml
syntax:
  parser: tria
  grammar_root: more
  start: program
  grammar_modules:
    - name: base
      source: "number = [0-9]+; expr = number;"
    - name: more
      imports: [base]
      overrides: [expr]
      source: "expr = number ('+' number)*; program = expr ';';"
```

Replace source by file to load a path relative to the manifest. Implicit
rule collisions, missing imports, cycles and invalid overrides fail.

## First-class stages

A derived profile may retain the inherited plan and interleave stages on
its named artifact boundaries:

```yaml
pipeline:
  stages:
    - name: audit
      artifact: analyzed
      engine: lua
      source: 'lshiba30.write("checked")'
      after: analyze
  relinquish_after: audit
```

The plan may also specify mull (inline source) or mull_file (a path). A
custom stage chooses exactly one before/after anchor and a required artifact
level. A programmatic stage can use callbacks through the Pipeline API
without scripts. The CLI switch `--relinquish-after parse` is a per-invocation
handoff: no later Shiba processing runs. Handoff and pipeline products are
frontend artifacts; consumers own subsequent decisions.

## ASDL typed ASTs

The native ASDL structural schema service remains available as syntax.ast.
A typed-model plugin uses the actual ASDL runtime and its std.typed_ast
library. The model describes the rules of the language, not an implicit
type system provided by Shiba:

```yaml
semantic:
  engine: asdl
  executable: /path/to/asdl-run
  schema: Expr.asdl
  root_type: expr
  file: model.lua
  stdlib: /path/to/ASDL/stdlib
extensions:
  asdl_transforms:
    - executable: /path/to/asdl-run
      schema: Expr.asdl
      root_type: expr
      file: transform.lua
      stdlib: /path/to/ASDL/stdlib
      phase: transform
```

Use the ASDL TypedAST example as the reference format. The typed ASDL
provider requires the external-process capability, even if CCAMR Lua in
ShibaCore is disabled.

## Diagnostics and semantic status

`--diagnostics json` outputs one structured diagnostic report to stderr;
`--diagnostics lsp` outputs LSP-oriented diagnostics/code-action information.
`--repairs` additionally gathers bounded preview/evidence records;
`--repair-index N` restricts generation to one diagnostic. These flags never
apply edits to files. `--semantic-status` reports the status in text mode.
`--require-checked` fails if the model did not report complete checking; use
the memory output path and handle the process exit code before consuming
the artifact.

MLVM profile lowering defaults to `frontend_ir.verification: checked`.
This requires a checked language semantic model and structural verification;
it does not prove equivalence of the lowering. For explicitly syntax-only
or incomplete experiments, set `verification: structural`. Graph output
then carries the actual semantic status rather than falsely implying that
language constraints were established.

## Interoperability services

In a build with Tourchstone interoperability enabled, a profile can declare
a trusted native library implementing Shiba's fixed public C callback ABI,
regardless of the implementation language:

```yaml
interop:
  modules:
    - name: custom
      language: C
      library: libcustom.so
      allow_execution: true
      exports:
        - symbol: parse_custom
          kind: handler
  services:
    - name: custom.parser
      kind: handler
      module: custom
      symbol: parse_custom
      hook: language
      hook_name: custom
```

A library declaration does not execute it. Installation of its service is
subject to native policy and explicit allow_execution. The declared symbol
must implement the existing sh_handler ABI. Pass and semantic exports use
their own fixed C ABI; scalar exports use explicitly declared signatures
and the programmatic Tourchstone invocation API. Do not infer native
signatures from symbol names.

For a native first-class pipeline stage, declare a pass export and a service
with kind: stage, stage (its name), artifact (required/preserved artifact
level), anchor (existing stage), and after (Boolean, default true). Explicit
dependencies can require a previous installer. The native module remains
owned by the translation until the stage and any handoff complete.
