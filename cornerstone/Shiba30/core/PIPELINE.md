# First-class frontend pipelines

Shiba30's pipeline is a frontend orchestration contract, not a native-code
backend. A **stage** has a unique name, a declared input artifact level, an
implementation and an observed completion record. The built-in stages also
produce a new artifact level. By default the real MuLL program in
`src/pipeline.mull` selects when to execute the built-in stages.

| Built-in stage name | Artifact at completion | Remarks |
| --- | --- | --- |
| `input` | `input` | Native input bytes; no native preparation yet |
| `prepare` | `prepared` | Profile preparation policy (or identity) |
| `parse` | `parsed` | Validated AST and provider CST |
| `analyze` | `analyzed` | Semantic services when enabled; analysis passes |
| `transform` | `transformed` | AST transformation passes and revalidation |
| `adapt` | `adapted` | Frontend graph/linear IR, only for IR targets |
| `serialize` | `serialized` | Exact requested encoding, not delivered |
| `deliver` | `delivered` | The requested sink has run |

Source-only targets skip parse through adapt. AST/CST targets skip adapt.
Profile installation and host-side reader/early token-macro callbacks precede
the native input stage. Consequently its bytes can be the profile's effective
prepared-input snapshot, not an original physical file; use the owning
translation's original_source()/original_filename() to retrieve that file.
Artifacts describe the pipeline position, not a proof of semantic correctness.
Parse produces a validated, untyped syntax artifact; relinquishing after it
does not run the semantic model. Analyze invokes the selected semantic model
before analysis callbacks when enabled. A custom MuLL program that omits
Analyze still checks semantics before any Transform callback. Analyze may be
revisited after Transform; the artifact remains transformed in that case.
The direct compatibility API sh_parse_c retains its immediate checking
behavior. Custom AST changes
invalidate semantic facts. After analyzed/transformed custom stages the active
model is rechecked when enabled. Use the independent semantic status to
distinguish checked, incomplete, invalid, stale and not-run states.

## Native C++ SDK

A profile may define or inherit a `pipeline_plan`. A derived profile can copy
and interleave its parent's plan without modifying that parent. An invocation
can replace the plan or override its relinquishment stage.

```cpp
#include <shiba30/frontend_core.hpp>
using namespace shiba30::frontend;

void install_project_pipeline(registry& r) {
    profile p;
    p.name = "scheme-audited";
    p.base = "scheme"; // already installed in r
    p.pipeline = r.resolve(p.base).pipeline;
    const Stage audit{"ast-audit", artifact_level::parsed, [](sh_context* c) {
        write_stage_payload(c, "AST root: " + std::to_string(sh_root(c,SH_AST)));
        return 1;
    }};
    const Stage consumer{"consumer-ready", artifact_level::adapted, [](sh_context* c) {
        return sh_instruction_count(c)>0 ? 1 : sh_fail(c,"missing frontend IR");
    }};
    p.pipeline->add(audit).after("parse",audit);
    p.pipeline->add(consumer).after("adapt",consumer);
    p.pipeline->relinquish_after(consumer,
        [](const sh_context* result,std::string_view stage,artifact_level artifact) {
            // Hand the borrowed graph to a trusted external IR consumer.
            // Do not store pointers into result from inside this callback.
            return stage=="consumer-ready" && artifact==artifact_level::adapted &&
                   sh_instruction_count(result)>0;
        });
    r.add_profile(std::move(p));
}

// The caller owns the returned translation, including its context and the
// native callbacks that belong to it, until moved or destroyed.
auto check_and_handoff(const registry& r,std::string_view code) {
    options o;
    o.target="graph";
    auto t=r.compile("scheme-audited",code,"program.scm",o);
    if(!t.ok())throw std::runtime_error(t.error());
    if(!t.relinquished())throw std::runtime_error("expected frontend handoff");
    return t;
}
```

`Stage` is a copyable definition that can be used in several plans. Construct
it with a native callback, `Stage::script(...)`, or `Stage::eqsat(...)`.
Register it with `add` before using it as a placement anchor, a placed stage
or a relinquishment point. An existing name can also identify a stage.

A successful relinquishment is a genuine control transfer: the dispatcher
records the selected stage, invokes the optional handoff callback, unwinds
the MuLL program and never advances to another stage. This is not a failure
and does not clear native results. The `translation` still owns its native
context, graph/AST, original input, semantic facts, diagnostics and stage
payloads. `handoff_stage()`, `artifact()`, `pipeline_trace()` and
`stage_payload(name)` identify what was transferred. A requested stop that
the target or custom MuLL program skips is an error before delivery.

`handoff_bytes_available()` distinguishes unavailable bounded snapshots from
valid empty input. `handoff_bytes()` gives raw bytes at input/prepared,
a bounded JSON inspection snapshot at parsed/analyzed/transformed/adapted,
or the exact serialized payload after serialize. A graph snapshot includes
semantic state, current structural verification label/effects/provenance if
available; it is not an implicit executable MLVM module. The snapshot is
taken at handoff and remains an inspection product even if the caller edits
the retained context afterwards. If JSON encoding fails or exceeds the
policy's output limit, the owning context and callback still retain the
artifact. After deliver, the sink has already run; its effect is not undone.
Choose serialize or an earlier stage when the external consumer alone should
deliver.

Custom stages preserve their declared artifact level. Native callbacks can
change ASTs at parsed/analyzed/transformed and graphs at adapted, while the
host enforces appropriate structural checks and invalidates obsolete IR
verification. Input/prepared and serialized/delivered artifact stages are
read-only except for their independent output payload. The callbacks may call
`sh_pipeline_write` / `write_stage_payload` to produce binary-safe output for
inspection and subsequent stages, but these bytes never replace the normal
final target or go to its sink. New phase transitions require a host stage;
a custom stage cannot simply claim a new artifact without the host doing the
work.

Placement can anchor on any built-in stage or custom stage. Each custom stage
is placed once and may execute at most once per translation; collisions,
cycles, depth overflow and artifact mismatches fail. Multiple stages at the
same anchor execute in placement order. A custom stage is run immediately
before or after the named anchor, provided the target actually runs that
anchor. Relinquishment after an anchor is **before** its after-stages.
A stage not placed automatically can be invoked explicitly by MuLL.
Native callback state retained by a user is trusted and must synchronize any
shared mutable captures across translations.

## EquinoxNG equality saturation

`Stage::eqsat` supplies Shiba30's native equality-saturation stage using
`third_party/equinox-ng`. It defaults to `eqsat-rewrite` at the parsed artifact.
The shipped `scheme-eqsat` profile places it after parsing with default
rules for single-operand `and` and `or`. Try it with:

```sh
printf '(and (or 7))\n' | shiba-front --profile scheme-eqsat --trace-pipeline
```

Other profiles can register and place it with their own rules. For example,
a grammar whose `group` nodes are semantically transparent can use:

```cpp
using namespace shiba30::frontend;
auto x = rewrite_term::var("x");
auto group = rewrite_term::node("group", "", {x});
auto rewrite = Stage::eqsat({{group, x}});
pipeline_plan plan;
plan.add(rewrite).after("parse", rewrite);
```

Rules match node kind, exact text and ordered children. A variable stands for
a subtree, and every variable used on the right must be bound on the left.
Only register rules that preserve the selected language's semantics. The stage
saturates the reachable AST, then publishes a strictly smaller equivalent
tree if available. A stage with no rules or no cheaper equivalent leaves the
AST unchanged. Unchanged subtrees at matching positions keep their node IDs;
new nodes use the prepared-source span of the replaced site. The CST and
source bytes stay available as before. Shiba30 checks the rewritten AST
contracts and invalidates obsolete semantic facts.

The stage is bounded by term, depth, e-graph node, iteration and work limits.
Hitting a limit fails the stage instead of publishing a partial rewrite. To
use another AST artifact, select `analyzed` or `transformed` when constructing
the stage and place it at the corresponding point. Source-only targets skip
these stages. Eqsat is native and needs no script provider.

## Manifest and CLI

This derived Scheme profile declares two stages with different toolchains,
inherits the standard MuLL program and relinquishes before serialization:

```yaml
language: SchemeAudited
extends: scheme
pipeline:
  stages:
    - name: root-report
      artifact: parsed
      engine: mull
      after: parse
      source: |
        val S <- FS:Shiba;
        val n <- S:Node(S:Root());
        S:Write(n:kind);
    - name: graph-report
      artifact: adapted
      engine: lua
      after: adapt
      source: |
        lshiba30.write(shiba.data)
  relinquish_after: graph-report
```

`engine` may be `mull`, `lua` (CCAMR) or `tcl` (Xtl) when enabled in the
build. For a script stage, `source` or `file` supplies exactly one script;
`before` or `after`
supplies exactly one insertion anchor. Names must refer to an already
registered stage; built-ins need no registration. An optional `pipeline.mull`
or `pipeline.mull_file` replaces the orchestration program. Stage script
engines run fresh and read the declared artifact, while their output is
captured as a named stage payload. In Lua and Tcl, the normal `shiba.source` /
`shiba_source` contains source bytes while `shiba.data` / `shiba_data`
contains the stage artifact: source bytes, bounded AST or graph JSON, or
serialized bytes, according to level. Existing read-only AST and semantic
queries remain available. Native stages support mutation; script stages
are intentionally read-only, with their own outputs.

Select the native rewrite engine with `engine: eqsat` and supply inline
`rules` instead of `source` or `file`. Its `name` and `artifact` are optional
and default to `eqsat-rewrite` and `parsed`. A term is either `{var: name}` or
a mapping with `kind`, optional `text` (default empty) and optional `children`
(default empty). For example:

```yaml
language: SchemeEqsat
extends: scheme
pipeline:
  stages:
    - engine: eqsat
      after: parse
      rules:
        - left: {kind: scheme.and, children: [{var: expression}]}
          right: {var: expression}
```

Running `shiba-front --manifest SchemeEqsat.yaml --trace-pipeline program.scm`
with `(and 7)` as input will include `eqsat-rewrite` in the trace and leave
`7` as the reachable expression.

```sh
shiba-front --manifest SchemeAudited.yaml --target graph --trace-pipeline program.scm
shiba-front --profile scheme --relinquish-after parse --trace-pipeline program.scm
```

The standard driver records the trace and sends the relinquished artifact to
stdout without running the usual later stages. Supply a graph/linear target
when relinquishing at adapt. The manifest is trusted project configuration;
an explicit restricted policy denies new script stages and custom MuLL
orchestration. The built-in MuLL control program is part of the trusted host
and remains available under that policy. Arbitrary native callback execution
is not an OS sandbox.

## Explicit MuLL orchestration

The stage catalog is exposed through the native C and C++ APIs. In the
orchestration program use `FS:Shiba:Stage(name)` for manually placed stages
and `FS:Shiba:StagePayload(name)` for previous output. A program may transfer
control at runtime via `FS:Shiba:Relinquish()`, which returns the latest
completed stage artifact and immediately stops the script. Existing MuLL
programs calling the original built-ins continue to function.

```mull
val S <- FS:Shiba;
if S:Preprocessing() { S:Preprocess(); } else { S:UseInput(); }
S:Parse();
S:Stage("my-manual-stage");
S:Relinquish();
# This next operation is never reached.
S:Transform();
```

A script stage using MuLL has a **read-only** smaller FS:Shiba interface:
Source, Artifact, StageName, Count, Root, Node, SemanticStatus,
InstructionCount, Instruction, EdgeCount, Edge, StagePayload, Write.
The host's orchestrator, not the script stage, controls pipeline transitions.
Both script output and stage payloads are subject to the active policy limits.

## C embedding

The ABI additions are in `shiba30.h`. Register a `sh_pipeline_stage` with
`sh_pipeline_add_stage`, a script stage with `sh_pipeline_add_script`, or an
EquinoxNG rewrite stage with `sh_pipeline_add_eqsat`; place it using
`sh_pipeline_place`. Configure a borrowed callback using
`sh_pipeline_relinquish_after`. Query the catalog with
`sh_pipeline_stage_count/at`, completion records with
`sh_pipeline_trace_count/at`, and the transferred context with
`sh_pipeline_relinquished`, `sh_pipeline_artifact`,
`sh_pipeline_handoff_bytes` and the established tree/graph/semantic APIs.
Callbacks receive borrowed pointers only until the callback returns.
The C caller keeps ownership of its context throughout and decides when to
free it. `sh_pipeline_reset` clears the configured custom stages, placements,
stop and custom MuLL source; each new compilation clears the previous result.
The direct compatibility APIs `sh_parse_c` and `sh_preprocess` bypass the
first-class compilation pipeline as before.

See `tests/frontend_pipeline.cpp` for executable C ABI and C++ SDK examples.
