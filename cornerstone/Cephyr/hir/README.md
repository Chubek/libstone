# Cephyr HIR

`cephyr-hir` is a target-independent, typed SSA intermediate representation and
tool for Cephyr. It sits between the C frontend's semantic lowering and the
existing Archon MachineIR v1 backend:

```text
C source
  -> Cephyr frontend / checked semantics
  -> HIR text            (typed SSA, named values, explicit block arguments)
  -> analyses            (constants, known bits, ranges, liveness, loops, alias)
  -> rewrites            (canonicalisation, folding, strength reduction, ...)
  -> schedule            (dependency + resource list scheduling)
  -> legalisation        (narrow integers -> i64 carrier, select -> branchless)
  -> Archon MachineIR v1 (cephyr::mir / Gated backend)
  -> assembler, linker, or another MIR consumer
```

The generated MachineIR is verified with the same `cephyr_verify_mir` entry
point the Cephyr driver uses. A successful invocation never publishes output
that failed verification.

## Quick start

```sh
# Build only the HIR tool from an existing Cephyr build tree.
cmake --build build/cephyr-profiles-make --target cephyr-hir -j4

# Optimise and lower one module.
build/cephyr-profiles-make/cephyr-hir \
  --catalog=cornerstone/Cephyr/hir \
  --opt=2 \
  cornerstone/Cephyr/hir/tests/fixtures/algebra.hir

# Inspect the rewritten HIR, analysis facts or counters.
cephyr-hir --emit=hir      --no-cache algebra.hir
cephyr-hir --emit=analysis --no-cache algebra.hir
cephyr-hir --emit=stats    --no-cache algebra.hir

# Render diagnostics as compiler text, JSON or SARIF.
cephyr-hir --diagnostics=json bad.hir
```

`--opt=0` still runs verification, scheduling and lowering; it disables the
rewrite passes and the cleanup passes (CSE, DCE, block-parameter and branch
folding). An explicit `--pass` list keeps cleanup enabled. `--no-cache` disables the content-addressed memo cache. The
catalog directory defaults to the installed data directory, then the source
tree; override it with `--catalog` or `CEPHYR_HIR_CATALOG`.

## Text format

The grammar is deliberately small and line oriented. Comments start with `#`.
Names are function-scoped and must be unique.

```text
hir 1
module 1 0                       # functions, declarations (informational)
declare @touch i64 (ptr)         # external symbol and exact signature

function @read_write i64 (ptr %p) {
entry:
  %v: i64 = load %p
  %one: i64 = const 1
  %w: i64 = add %v, %one
  store %p, %w
  %c: i64 = call @touch(%p)
  ret %w
}
```

| Form | Meaning |
| --- | --- |
| `%r: T = const N` | Integer literal normalised to `T` |
| `%r: T = copy %x` | Identity |
| `%r: T = add/sub/mul %a, %b` | Wrapping N-bit arithmetic |
| `%r: T = div.s/div.u/rem.s/rem.u %a, %b` | Total division/remainder |
| `%r: T = and/or/xor %a, %b` | Bitwise |
| `%r: T = shl/lshr/ashr %a, %n` | Shift count masked to `bits-1` |
| `%r: i1 = eq/ne/slt/sle/ult/ule %a, %b` | Boolean result |
| `%r: T = select %c, %a, %b` | `%c` must be `i1` |
| `%r: T = zext/sext/trunc %a` | Explicit width conversion |
| `%r: ptr = ptr.add %p, %n` | Byte-wise pointer arithmetic |
| `%r: T = load %p` | Typed load; width/signedness from `T` |
| `store %p, %v` | Typed store |
| `%r: T = call @f(%a, ...)` | Direct call with a declared/defined signature |
| `br L(%a, ...)` | Branch with simultaneous block arguments |
| `cbr %c, T(%a, ...), F(%b, ...)` | Conditional branch |
| `ret %v` / `ret` / `trap` | Terminators |

Types are `i1`, `i8`, `i16`, `i32`, `i64`, the unsigned `uN` spellings, `ptr`,
`func_ptr`, `f32` and `f64`. `i1` is the boolean carrier and is always treated
as unsigned.

## Catalog

`hir/*.hirpass`, `*.hiranalyze` and `*.hirlower` are versioned JSON inputs.
They are data, not executable code; the tool validates them at load time.

### Rewrite pass

```json
{
  "version": 1,
  "id": "strength-reduce",
  "summary": "Replace power-of-two multiply/divide/remainder.",
  "phase": "strength",
  "min_opt": 1,
  "rules": [
    {
      "name": "mul-pow2-rhs",
      "match": {"op": "mul", "args": [{"bind": "$x"}, {"bind": "$k"}]},
      "where": [{"kind": "is-pow2", "var": "$k"}],
      "replace": {"op": "shl", "args": [{"bind": "$x"}, {"log2": "$k"}]}
    }
  ]
}
```

Patterns: `bind`, `int`, `op`, `any`. Replacement-only producers: `log2`,
`mask`, `all_ones`, `neg`, `fold`. Guards: `is-constant`, `is-zero`, `is-one`,
`is-all-ones`, `is-pow2`, `is-nonzero`, `same`, `fits-unsigned`, `fits-signed`,
`type-bits-at-most`, `type-bits-at-least`, `same-type`. A replacement may only reference
variables bound by its own match; `hir.catalog.unbound` is reported otherwise.

A nested matching expression must be pure. Rewrites replace one root operation
at a time; dead producers are removed by DCE. Nested instruction replacement is
intentionally rejected rather than materialising hidden temporaries.

### Analysis

```json
{"version": 1, "id": "known-bits", "kind": "known-bits", "summary": "..."}
```

Kinds: `use-def`, `dominance`, `liveness`, `constant-propagation`,
`known-bits`, `range`, `loop-info`, `alias`, `register-pressure`,
`statistics`.

### Lowering stage

```json
{
  "version": 1,
  "id": "schedule",
  "kind": "Schedule",
  "input": "rewritten-hir",
  "output": "scheduled-hir",
  "summary": "...",
  "schedule": {
    "enabled": true, "window": 16,
    "alu_latency": 1, "mul_latency": 3, "div_latency": 20,
    "load_latency": 4, "store_latency": 1, "branch_latency": 1,
    "call_latency": 8,
    "alu_ports": 2, "mul_ports": 1, "div_ports": 1,
    "load_ports": 1, "store_ports": 1, "branch_ports": 1, "call_ports": 1
  }
}
```

The stages are fixed in responsibility even when their IDs are selected:
`VerifyHIR`, `AnalyzeHIR`, `RewriteHIR`, `Schedule`, `LowerSelect`,
`LegalizeTypes`, `EmitArchonMIR`.

## What the rewrites cover

The checked-in catalog is intentionally broad but conservative:

| File | Focus |
| --- | --- |
| `canonicalize-identities` | zero/one/all-ones identities, self cancellation, shifts by zero, comparison self-facts, select true/false/same, copy |
| `constant-fold` | literal arithmetic, bitwise, shifts, comparisons, conversions |
| `strength-reduce` | multiply/unsigned divide/unsigned remainder by powers of two; add-self to shift |
| `reassociate-constants` | add/mul/and/or/xor constant chains |
| `boolean-absorption` | `x & (x | y)`, `x | (x & y)` |
| `arithmetic-cancel` | `(x + y) - y`, `(x - y) + y`, repeated subtraction |
| `bitwise-reassociate` | adjacent constant masks |
| `comparison-canonicalize` | width-one comparisons against 0/1 |
| `select-canonicalize` | negated/redundant width-one select conditions |
| `conversion-simplify` | redundant widening/narrowing chains |
| `copy-propagation` | copy elimination ahead of CSE/DCE |

The engine also performs global dominator-aware CSE, dead code elimination,
block-parameter folding and constant-condition branch folding. All passes are
run to a bounded fixpoint (`--iterations`, default 32) and are restartable after
each successful rewrite; a mutation can never leave a dangling instruction
reference.

## Diagnostics

Cephyr's `cephyr::Diagnostics` collector now supports:

- stable dotted codes and source locations,
- attached notes and a fix-it replacement,
- text, structured JSON and SARIF 2.1.0 rendering,
- warning promotion through the existing `warnings_as_errors` path.

HIR uses codes with a stage prefix so a consumer can branch without parsing the
message:

```text
hir.parse.*        lexical/grammar/operand errors
hir.verify.*       SSA, type, dominance, block, call and terminator errors
hir.catalog.*      catalog version, shape, duplicate, guard and binding errors
hir.rewrite.*      rewrite-time structural failures
hir.schedule.*     dependency cycles or stalled scheduling
hir.lower.*        unsupported lowering, MIR verification, unreachable blocks
hir.pipeline.*     unknown pass/analysis selection
```

`--diagnostics=json` emits one object with `version`, `engine` and a
`diagnostics` array; each record has `code`, `level`, `message`, `location`,
optional `notes` and optional `fix`.

## Memoisation

Three layers are active:

1. **Rewrite memo.** A per-invocation table records whether an exact
   instruction shape (opcode, type, operand identities and operand constants)
   failed a rule. A constant fact change produces a new key, so a newly enabled
   rule is never hidden. Counters: `memo_hits`, `memo_misses`.
2. **Analysis memo.** Facts are keyed by the structural hash of the function.
   Rewrites change the hash, so stale facts cannot be reused. Counters:
   `analysis_hits`, `analysis_misses`.
3. **Content cache.** The lowered MIR is stored under a key covering the source,
   catalog fingerprint, optimisation level, selected passes/analyses and
   scheduling parameters. Writes are atomic. `--no-cache` disables it and is
   the right choice for benchmarking. Counters: `cache_hits`, `cache_misses`.

The cache is a build artifact, not an equivalence proof. A cache hit is only
returned when the stored payload starts with `archon-mir 1`.

## QSynth probe

`cornerstone/Cephyr/HIR.qs` is a QSynth program written in the 16-bit fragment
of HIR's total word algebra. `hir/HIRProbe.lang` supplies the language. The
program is a 32-equation conformance check for the rewrite algebra (identities,
strength reduction, reassociation, absorption, select and cancellation):

```sh
python3 cornerstone/Cephyr/hir/tests/test_qsynth_probe.py
```

The repository's `QSynth/native.cpp` expects an Armory header that is not in
this checkout. The probe does not use the Armory rewrite/e-graph service, so the
test builds a small s7 runner whose Armory hooks fail explicitly if called;
generation and execution still use QSynth's real frontend, backends and word
semantics.

## Mahak benchmark and tuning

`hir/bench/tune.py` treats `cephyr-hir` as a Mahak custom-command target and
measures:

- process wall time (optimizer/compile speed),
- `MAHAK-METRIC` counters parsed from `cephyr-hir` stderr,
- emitted `archon-mir 1` bytes (storage),
- estimated scheduled cycles (a code-speed proxy).

The search runs a full grid, then two coordinate-refinement rounds. It writes
`bench/tuned.json`, `bench/TUNED.md` and the raw Mahak sessions under
`bench/results/`. The cache is disabled during measurement.

```sh
python3 cornerstone/Cephyr/hir/bench/tune.py --rounds 3 --repetitions 3
```

The selected configuration is a measurement result on this host, not a
universal default. Wall time is sensitive to host load; storage and cycle
counters are deterministic for a given binary and catalog.

## Tests

```sh
python3 cornerstone/Cephyr/hir/tests/test_hir.py
python3 cornerstone/Cephyr/hir/tests/test_qsynth_probe.py
python3 cornerstone/Cephyr/hir/tests/test_catalog.py
```

`test_hir.py` runs the real executable over every fixture and checks parsing,
rewriting, scheduling, MachineIR verification, JSON diagnostics, analysis
output, statistics and cache behaviour.

## Explicit limits

- Function value names are unique; block-local shadowing is not accepted.
- The entry block has no parameters, matching Archon MachineIR.
- `select` lowers branchlessly only for integer results; pointer/float select is
  rejected rather than silently introducing a CFG.
- Narrow integers are carried as canonical sign/zero-extended `i64` values with
  explicit `trunc`/`zext`/`sext` boundaries.
- Shifts use a masked count (`bits-1`); constant counts are emitted directly.
- Calls require a declaration or a definition with an exact signature.
- Unreachable blocks are removed before scheduling; the verifier reports them
  as warnings first.
- `f32`/`f64` values parse and lower their memory forms, but the rewrite catalog
  and selectivity currently focus on integer operations. Float rewrites need
  NaN/signed-zero rules and are deliberately not guessed.
- The HIR tool does not replace the Cephyr driver's C pipeline yet. It consumes
  HIR text and produces verified MachineIR; wiring the C frontend to emit HIR is
  a separate pipeline change.
