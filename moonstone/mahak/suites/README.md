# Benchmark suites for Mahak

Three manifests measure Cephyr as it exists today. A fourth, `dynamo-ir.json`,
is the opt-in profile for benchmarking Dynamo IRs (see the last section). They take explicit tool
paths, so the same file measures a baseline build and a candidate build without
editing the suite:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mahak -j

mahak validate moonstone/mahak/suites/cephyr-optimization.json
mahak run moonstone/mahak/suites/cephyr-optimization.json \
  --store /tmp/cephyr-profile \
  --param compiler="$PWD/build/cephyr" \
  --param target=x86_64-linux-gnu
mahak compare <baseline-session> <candidate-session> --store /tmp/cephyr-profile
```

`compiler` is the Cephyr executable. It defaults to `cephyr` on `PATH` but is
normally overridden. `target` defaults to `x86_64-linux-gnu`. An override may
name a value that is not in the declared matrix: overriding a tool path is the
intended use.

## `cephyr-optimization.json`

Blackstone off (`--no-blackstone`) versus on (`--blackstone`), with FactIR
disabled on both sides so the MIR rewrite pass is the only variable.

| Benchmark | Purpose |
| --- | --- |
| `phi-join`, `cse-dominance` | cross-block facts and dominance-based CSE |
| `stress-dense`, `stress-sparse` | rewrite pressure |
| `stress-inert` | what every user pays when the pass finds nothing |
| `join-disagree-control` | two branches supply *different* constants; an unsound fold fails the exit-code oracle |
| `memory-effects-control` | load/store side effects must survive |

Each case records `compile_wall` (build metric), `wall`, `cpu_user`,
`cpu_system`, and `max_rss` (runtime metrics). Warm-up is excluded, raw samples
are retained, and an oracle failure invalidates the timing samples instead of
dropping them.

## `cephyr-incremental.json`

`full-build` compiles five translation units and links them; `single-unit`
compiles one unit (compile-only, no oracle). Compare the two sessions to price a
one-unit rebuild against a full rebuild, which is the number an incremental
cache must beat.

`fixtures/project/shared.h` defines `EXPECTED_SUM`. Editing it changes the
program's expected answer, so a stale cached object fails the oracle rather than
producing a fast, wrong build. The private header `private_a.h` is included by
exactly one unit.

Not observable through a manifest today, and therefore not reported: the number
of translation units actually recompiled, and `.text` size. Both need a runner
script or an SDK measurement; Mahak never invents them.

## `cephyr-abi.json`

By-value aggregate interoperability in both directions, plus an all-reference
control:

- `cephyr-caller`: Cephyr compiles the caller, the reference compiler the callee.
- `cephyr-callee`: the reverse.
- `reference-control`: both from the reference compiler.

The fixture pair covers a register-passed record, a mixed integer/floating
record, and a five-word stack-passed record. The control proves the pair is
sound before any cross-compiler result is read.

On this host both Cephyr directions are a **coverage gap**, recorded as
`build_failed` with Cephyr's own diagnostic:

```
fixtures/abi_callee.c:6: error[cephyr.abi.aggregate]:
  by-value aggregate ABI is only supported on the bundled RV64IM LP64 backend
```

That is the intended outcome: an unsupported feature is a labelled gap, never a
pass. Compiling the same pair with `--target=riscv64-linux-gnu` also rejects the
`double` member, which matches the documented integer/pointer restriction; a
compile-only RV64 case is the natural next addition.

## Reading the first measurements

One release run of `phi-join` on this host:

- `compile_wall`: 35.6 ms (`--no-blackstone`) vs 28.8 ms (`--blackstone`).
- `wall`: median ~220 µs with one ~2.2 ms outlier per side.

The kernel runs for about 200 µs, so process start-up dominates `wall`; at this
size a runtime difference is not interpretable. `compile_wall` is the only
metric with signal in this suite until a long-running, runtime-input kernel with
a checked checksum is added. Those numbers are a single observation, not a
conclusion about the pass.

## Dynamo IR profile (opt-in)

`dynamo-ir.json` is the `dynamo` Mahak profile for Dynamo IRs. It is used only
when a user explicitly asks for IR measurements; no Dynamo example or pipeline
enables benchmarking by default.

```sh
mahak validate moonstone/mahak/suites/dynamo-ir.json
mahak plan moonstone/mahak/suites/dynamo-ir.json --format json
mahak run moonstone/mahak/suites/dynamo-ir.json \
  --profile dynamo \
  --store /tmp/dynamo-profile \
  --param dynamo="$PWD/build/dynamo"
mahak compare <baseline-session> <candidate-session> \
  --profile dynamo --store /tmp/dynamo-profile
```

The suite compares three targets over four illustrative IR projects: a
control-plane-only build (`dynamo-control`), an analysis facet
(`dynamo-analysis`), and a rewrite facet with obligation discharge
(`dynamo-rewrite-proof`). The control target is the cost-of-nothing baseline;
it is what every facet must beat.

| Benchmark | IR project | Purpose |
| --- | --- | --- |
| `linear-3ac-constprop` | `cornerstone/Dynamo/examples/01-linear-3ac` | constant propagation over a linear IR |
| `graphical-ssa-dce` | `cornerstone/Dynamo/examples/02-graphical-ssa` | dead-code elimination with a refinement obligation |
| `stack-vm-facts` | `cornerstone/Dynamo/examples/03-stack-vm` | stack-effect analysis over a virtual machine |
| `smt-superopt-candidate` | `cornerstone/Dynamo/examples/06-smt-superopt` | bounded synthesis over a small grammar |

Fixture paths point at the example projects themselves, so the measured inputs
stay the authoritative copies. `dynamo` defaults to the executable on `PATH` and
is normally overridden with `--param dynamo=...`, as with `compiler` above.

The manifest validates and plans without a Dynamo driver. **Running** it needs
one: the commands `build`, `check` and `facet` are the planned driver verbs
described in `cornerstone/Dynamo/docs/03-defining-an-ir.md`. Until that driver
exists, a `run` records `spawn_failed` as a harness failure rather than a
result. No numbers for this suite have been collected.

Custom metrics `ir_nodes` and `candidates` are emitted by the driver as
`MAHAK-METRIC {"name":"ir_nodes","unit":"nodes","value":N}` records; `wall` and
`compile_wall` come from the harness. An oracle failure invalidates the timing
samples instead of dropping them. See
[`cornerstone/Dynamo/docs/07-benchmarking.md`](../../../cornerstone/Dynamo/docs/07-benchmarking.md)
for the profile contract.
