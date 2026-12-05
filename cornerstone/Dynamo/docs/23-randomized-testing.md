# 19 — Randomised differential and fuzz testing

Status: **evidence harness** (completion round 1, W05). This document explains
what `host/tests/randomized_differential_test.cpp` and
`host/tests/fuzz_inputs.py` do, how to reproduce their output, what they cover,
what they do **not** cover, and what they found on revision `4928da1e`.

> **Evidence, not proof.** A randomised run that passes shows that the sampled
> terms agreed. It is *not* a proof of equivalence for any width. Nothing in
> this document upgrades a sampled result to `proved`; see
> [docs/17-bitvector-semantics.md](17-bitvector-semantics.md) §10 and the
> verdict rules in [docs/18-execution-contract.md](18-execution-contract.md).

## 1. Two harnesses

| Harness | What it exercises | Runtime |
|---|---|---|
| `host/tests/randomized_differential_test.cpp` | three independent implementations of `dynamo.semantic-model/v1` on the same generated term: `sem::eval`, `dynamo::oracle`, and a recursive reference evaluator built on `dynamo::bitvec_ref` | ~0.3 s at `-O2` for 100 000 cases; ~3.7 s under ASan+UBSan |
| `host/tests/fuzz_inputs.py` | the public text/binary readers through `driver/dynamo` (`verify --program`, `verify --register-bytecode`, `verify --stack-bytecode`, `semantic`), plus a compiled shim for the C++-only parsers (`sem::sexp_to_expr`, `SemanticModel::from_json`) | ~1 min 45 s for the default 6 targets × 15 mutation classes × 3 cases |

Both are deterministic. Neither touches the network.

## 2. The randomised differential test

### 2.1 What is compared

Each generated term is evaluated by three engines, all in the same process:

1. **canonical** — `dynamo::sem::eval` (`host/include/dynamo/semantic.hpp`);
2. **oracle** — `dynamo::oracle::evaluate` (`host/include/dynamo/oracle.hpp`),
   written from the specification text rather than from the evaluator;
3. **reference** — a small recursive evaluator in the test itself that calls the
   `dynamo::bitvec_ref` primitives (`host/include/dynamo/bitvec_ref.hpp`) using
   the width rules of [docs/17](17-bitvector-semantics.md) §1–§6 and §13.

A case passes only when all three agree on definedness, bit pattern and width,
and on whether the machine trapped. The reference engine is the third opinion:
it can catch a bug that the evaluator and the oracle share, which a two-way
differential cannot.

### 2.2 The grammar

Binary `add sub mul and or xor shl lshr ashr udiv urem sdiv srem`; comparisons
`eq ne ult ule ugt uge slt sle sgt sge`; unary `not neg`; conversions `zext sext
trunc bitcast`; `select`; constants and free variables. Constants are drawn from
a boundary-biased set (0, 1, all-ones, sign bit, sign bit + 1, all-ones − 1,
random) so that carry chains, sign extension, saturating shifts and the
`min_w / -1` division case are hit often rather than rarely.

Three deliberate imperfections are generated on purpose, because the normative
text defines them:

* **mixed widths** — 25 % of binary nodes take independent operand widths, and
  the operation width is the node width (§13);
* **non-maximal node width** — 10 % of binary nodes declare a width that is not
  `max(operand widths)`, exercising the §13 truncation rule;
* **wide predicates** — 20 % of comparisons declare a result width larger than
  1, exercising the zero-extension of the 1-bit predicate (§3).

`Var` nodes always reuse their variable's declared width; a variable whose
declared width disagreed with its environment value would be an ill-formed node
and is not part of the random grammar.

### 2.3 Seeding and reproduction

```
master seed : 0x5eedd1a4c0ffee11  (6840353914588491281)
```

The master seed is printed at the start of every run. Case *i* derives its own
seed from the master seed and its index with splitmix64, so the master seed
alone reproduces the run:

```sh
c++ -std=c++20 -O2 -I host/include \
    host/tests/randomized_differential_test.cpp -o /tmp/rd
/tmp/rd                                             # 100 000 cases, fixed seed
/tmp/rd --seed 0x1f2e3d4c5b6a7988 --cases 20000
/tmp/rd --seed 0x5eedd1a4c0ffee11 --case-index 417  # one derived case
/tmp/rd --widths 32-32 --cases 5000                 # one width only
```

| Flag | Meaning |
|---|---|
| `--seed N` | master seed (decimal or `0x…`) |
| `--cases N` | number of derived cases (the runtime knob) |
| `--widths a-b` | sampled width range, `1 <= a <= b <= 63`; width 64 is always sampled |
| `--depth D` | term depth, 1–6 (default 3) |
| `--case-index K` | run only derived case *K* |
| `--inject-divergence OP` | **harness self-check**: perturbs the reference engine for `OP` so the failure and shrinking path must fire; the run must exit 1 |

### 2.4 Failure reporting and shrinking

On a disagreement the test prints the case index, the case seed, the master seed
and the single-case reproduction command, the term in canonical S-expression
form, all three observations, the free-variable values, and a **shrunk** term.
Shrinking repeatedly replaces a subterm by a constant of the same width while
the same disagreement persists; a constant may only be replaced by a *simpler*
one (0, then 1, then all-ones, then the sign bit), so the process terminates.
The shrunk term is printed together with a ready-to-paste `kExpectations` line,
and the run exits non-zero.

The failure path is not dead code. It is exercised on demand:

```
$ /tmp/rd --inject-divergence Add --cases 200
SELF-CHECK  : INJECTED DIVERGENCE in the reference evaluator for op 'Add' — this run MUST fail and must print a minimised reproducer.
...
  minimal   : (Bitcast 50 (Not 50 (Add 50 (Const 15 0) (Const 42 0))))   (5 -> 5 nodes)
RESULT: FAIL (5 unexpected disagreements; 0 known divergences recorded)
$ echo $?
1
```

### 2.5 Sampled versus exhaustive coverage

The test ends with a coverage epilogue and never calls sampled coverage
exhaustive. From the default run (`--cases 100000`, seed `0x5eedd1a4c0ffee11`):

```
random cases evaluated : 100000 (undefined results: 9961)
distinct (op,width)    : 1824 pairs over 32 distinct grammar ops
                         (a few nodes legally carry width 1: comparison predicates and selects of them)
widths 9..63 sampled   : 55 of 55; root-width cases min=992(w10) max=16421(w64)
widths NOT sampled here: (none in 9..63)
width 64 edge cases    : always sampled (0, 1, 2^63, 2^64-1, top-bit patterns, random)
NOT re-proven here     : widths 1..8. Their EXHAUSTIVE tables live in docs/17 §11 and are checked pair-by-pair by host/tests/semantic_vectors_test.cpp.
stateful semantics     : outside the random grammar; only the table probes above (Parallel, Store, Freeze, traps) touch them.
verdict                : sampled evidence for 100000 terms, NOT a proof of equivalence for any width.
```

Read that as:

* **Exhaustive, elsewhere:** widths 1–8 are covered cell-by-cell by
  `semantic_vectors_test.cpp` against the literal §11 tables. This harness does
  not re-prove them and does not sample them.
* **Sampled, here:** each width in 9–63 receives on the order of a thousand
  terms. That is `O(10^3)` points from a space of `2^(2w)` operand pairs — a
  smoke test for width-dependent mistakes, not a verification.
* **Not covered by the random grammar:** `Load/Store/StateRead/StateWrite/Seq/
  Parallel/Trap/Freeze/Call`. They appear only as hand-built table probes.

### 2.6 The expectation table

The table is checked *before* any random generation, so a known defect is
visible on every run, and the run fails only when an entry's actual behaviour
differs from its recorded entry. Verdicts:

| Verdict | Rule |
|---|---|
| `expected-agree` | both engines must produce the recorded observation; a change fails the run |
| `known-divergence` | the exact recorded divergence must be reproduced. If the engines now **agree**, the entry is reported as `RESOLVED` and the run still passes, so a fix on another branch cannot break this harness — but the table must then be updated |
| `undefined-input` | the input is outside the defined domain; **both** engines must refuse and no value may be invented |

Current contents (revision `4928da1e`):

| Entry | Verdict | Observation |
|---|---|---|
| `o9-shl8-by-16count` | expected-agree | `(Shl 16 (Const 8 1) (Const 16 8))` → `0x0100/w16` in both engines |
| `o9-shl8-node-width-8` | expected-agree | hand-built width-8 shift over a 16-bit amount `0x100` → `0x01/w8` |
| `o9-ashr-8bit-80-by-1` | expected-agree | `ashr(0x80, 1)` at width 8 → `0xc0/w8` (sign fill) |
| `o9-ashr16-of-i8-80` | expected-agree | node width 16 over an 8-bit `0x80` → `0x0040/w16` (§13 tie-break) |
| `divergence-parallel-same-value-write` | expected-agree | **fixed**: both engines log the write and trap on the conflict (§9.2) |
| `divergence-freeze-void-statement` | expected-agree | **fixed**: `Freeze(Store …)` is undefined in both engines (§7) |
| `divergence-width0-division` | expected-agree | **fixed**: width 0 is refused by both under the §15 width gate |
| `undefined-udiv-by-zero`, `undefined-srem-by-zero`, `undefined-undef-operand`, `undefined-poison-operand` | undefined-input | both engines refuse |

**O-9 status.** `COMPLETION.md` records the historical pairs "1 vs 0" for an
8-bit left shift by a 16-bit count and "0x40 vs 0xc0" for a 16-bit arithmetic
shift of an 8-bit `0x80`. At this revision both engines use the *node* width
(docs/17 §1/§5, tie-broken by §13) and agree on all four reproducers, so the
O-9 entries are pinned as `expected-agree` with the historical values recorded
in the reason string. A regression would flip them to a mismatch and fail the
run naming O-9. The fix itself is W02's, not this harness's.

### 2.7 Divergences found by this harness (not fixed here)

All three are in `oracle.hpp` (W02's path) or in an out-of-domain node; they are
reported, recorded and left visible:

1. **Parallel write log vs state diff** — `docs/17` §9.2 requires the append-only
   write log precisely because a state diff cannot see a write whose value equals
   the pre-state value. The evaluator logs it and traps on the conflict with a
   sibling write; the oracle diffs state, misses the write and commits.
   Reproducer: `(Parallel 0 (StateWrite 0 "s" (Const 8 5)) (StateWrite 0 "s" (Const 8 7)))`
   with `slots["s"] = 5` — evaluator `trapped=1 (parallel write conflict)`,
   oracle `trapped=0 slots={s=0x7}`.
2. **`Freeze` of a void statement** — `docs/17` §7 says a statement (width 0) has
   no value to define and `freeze` of a void node is undefined. The evaluator
   returns undefined; the oracle returns `defined=1 width=0`.
   Reproducer: `(Freeze 0 (Store 0 (Const 8 3) (Const 8 9)))`.
3. **Width-0 division node** — width 0 is outside the value domain (§1). The
   evaluator falls back to `max(operand widths)` and yields `0x3`; the oracle
   reduces to width 0, sees a zero divisor and traps. Neither answer is
   normative; they differ, which matters because O-9 was also an ill-formed-node
   divergence.

## 3. The fuzz harness

### 3.1 Targets

| Target | Command | Surface |
|---|---|---|
| `ssa-json` | `dynamo verify --program FILE PROJECT` | SSA JSON reader (through the driver, schema-gated) |
| `register-bytecode` | `dynamo verify --register-bytecode FILE PROJECT` | DRVM v1 wire reader |
| `stack-bytecode` | `dynamo verify --stack-bytecode FILE PROJECT` | DSVM v1 wire reader |
| `semantic-model` | `dynamo semantic FILE` | semantic-model JSON report tool |
| `semantic-model-shim` | compiled shim → `SemanticModel::from_json` | the C++ entry point directly |
| `sexp` | compiled shim → `sem::sexp_to_expr` | the C++-only S-expression parser |
| `strict-replay` | `dynamo execute --replay FILE` | strict execution report reader and replay checker |

The driver path is the public surface; the shim exists because
`sexp_to_expr` has no CLI, and because running `from_json` directly lets the
sanitizer instrument the parser itself rather than the wrapper process.

Use `--host-binary`, `--semantic-binary`, and `--execute-binary` (or their
`DYNAMO_*_BINARY` environment equivalents) to select the built tools. The replay
target generates its seed by executing example 14 and requires the unmodified
report to replay successfully before mutating it. An explicitly requested
replay target fails if this positive control cannot run.

```sh
python3 host/tests/fuzz_inputs.py --targets strict-replay \
  --execute-binary build-completion/dynamo-execute-project \
  --seed 0xd1a4f0225eed0001 --per-class 12 --corpus build-completion/replay-corpus
```

With GCC 16.2.1, the unmodified report replayed successfully; all 132 mutations
were refused, with zero crashes and timeouts, in both the regular and
ASan/UBSan builds. Mutations included changes to an artifact payload, a stage
verdict and the report digest. This samples report handling; it does not prove
the replay checker correct.

### 3.2 Mutation classes

`empty`, `truncate`, `trailing-bytes`, `duplicate-key`, `oversized-int`,
`invalid-version`, `deep-nesting` (4000 levels), `unknown-op`, `wrong-arity`,
`nul`, `invalid-utf8`, `corrupt-magic`, `size-lie`, `unknown-opcode`, and
`bit-flip` (observational only).

A class is `must-refuse` when the contract forbids the shape outright
(`COMPLETION.md` P0 item 3: duplicate fields, trailing input, invalid widths,
unknown operations, malformed arities, lossy round trips). Accepting a
`must-refuse` input is a finding. A single bit flip may still be a well-formed
document, so a bit-flip acceptance is counted in the summary and is **not** a
finding. Invalid UTF-8 and NUL bytes are `must-refuse` for JSON documents but
observational for the byte-oriented S-expression grammar, which has no encoding
contract.

### 3.3 Verdicts and exit status

| Verdict | Meaning |
|---|---|
| `refused` | non-zero exit with a diagnostic (good) |
| `accepted` | exit 0 — a finding only for `must-refuse` classes |
| `crashed` | signal, exit ≥ 128, or an ASan/UBSan/leak report — always a finding |
| `timed_out` | no result within the timeout — always a finding |

Findings are minimised by bounded byte-level delta debugging (120 probes) and
written to the corpus directory named by the SHA-256 of the minimised payload,
with one `MANIFEST.jsonl` line per finding (target, mutation, verdict, original
and minimised hash, sizes, master seed). Minimisation preserves the *defect
class*, not merely acceptance: a duplicate-key finding must still contain the
duplicated top-level key, an oversized integer must still contain an
out-of-range literal, and so on, so delta debugging cannot drift into an
unrelated valid document. The exit status is non-zero only when there is a
finding.

### 3.4 Results at revision `4928da1e`

Default run (seed `0xd1a4f0225eed0001`, 3 cases per class, 1 min 45 s):

| Target | refused | accepted | crashed | timed out |
|---|---|---|---|---|
| `ssa-json` | 33 | 0 | 0 | 0 |
| `register-bytecode` | 24 | 0 | 0 | 0 |
| `stack-bytecode` | 24 | 0 | 0 | 0 |
| `semantic-model` | 15 | 12 | 0 | 0 |
| `semantic-model-shim` | 18 | 9 | 0 | 0 |
| `sexp` | 14 | 7 | 0 | 0 |

15 unique findings, all `accepted-but-must-refuse`. **No crash and no timeout on
any target, with and without sanitizers.** Both bytecode readers refused
truncation, trailing bytes, corrupt magic, a lying instruction count, an unknown
opcode, NUL bytes and every bit flip in the sampled positions. The SSA reader
refused every duplicate key, unknown op, wrong arity, oversized integer and
trailing byte.

The findings cluster in the semantic-model reader (`semantic.hpp`). Minimal
reproducers, all accepted with exit 0:

```sh
# duplicate key accepted; report says validation_ok: true
$ dynamo semantic dup-min.sem.json
{"protocol":"dynamo.semantic-report/v1","name":"x","version":"1.0.0",...}

# out-of-range version component silently becomes 2^32-1 (lossy parse)
$ dynamo semantic ver-min.sem.json
{"protocol":"dynamo.semantic-report/v1","name":"x","version":"4294967295.0.0",...}
```

with

```json
{"protocol":"dynamo.semantic-model/v1","protocol":"dynamo.semantic-model/v1","version":"1.0.0","name":"x","operations":[]}
{"protocol":"dynamo.semantic-model/v1","version":"9999999999999999999999999999999999999999.0.0","name":"x","operations":[]}
```

A raw NUL and a raw invalid-UTF-8 byte inside a JSON string are also accepted and
echoed into the report; these are the weakest findings (permissive text
acceptance, not corruption) and are reported as such. Reproduction of every
finding is in §5.

These are reported, not fixed: `host/include/dynamo/semantic.hpp` is W02's path
and raw-input hardening is W03's item.

## 4. Sanitizers

Both harnesses are sanitizer-clean on this revision (commands and output in §5):

* `randomized_differential_test.cpp` compiled with
  `-fsanitize=address,undefined`: 100 000 cases, no report, ~3.7 s.
* `fuzz_inputs.py` against an ASan+UBSan build of `dynamo-host` and
  `dynamo-semantic`, with the shim compiled under the same flags
  (`--per-class 2`, `--cxx-flags "-fsanitize=address,undefined"`): 14 unique
  findings, all `accepted-but-must-refuse`, and **0 crashed, 0 timed out** on
  every target:

  | Target | refused | accepted | crashed | timed out |
  |---|---|---|---|---|
  | `ssa-json` | 22 | 0 | 0 | 0 |
  | `register-bytecode` | 16 | 0 | 0 | 0 |
  | `stack-bytecode` | 16 | 0 | 0 | 0 |
  | `semantic-model` | 10 | 8 | 0 | 0 |
  | `semantic-model-shim` | 8 | 10 | 0 | 0 |
  | `sexp` | 10 | 4 | 0 | 0 |

  No AddressSanitizer, UndefinedBehaviorSanitizer or leak report appeared on any
  target. Findings remain the accepted-but-must-refuse cases listed above.

A sanitizer report would have been recorded here with its reproducer; none
occurred. The absence of a report is evidence about the sampled inputs only.

## 5. Reproduction log

```sh
cd cornerstone/Dynamo

# differential test (header-only; no build system needed)
c++ -std=c++20 -O2 -Wall -Wextra -I host/include \
    host/tests/randomized_differential_test.cpp -o /tmp/rd && /tmp/rd

# differential test under sanitizers
c++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I host/include host/tests/randomized_differential_test.cpp -o /tmp/rd-san
/tmp/rd-san

# the failure path, on purpose
/tmp/rd --inject-divergence Add --cases 200 ; echo $?   # 1

# fuzz harness (needs a built host binary)
cmake -S host -B build -DBUILD_TESTING=OFF
cmake --build build --target dynamo-host dynamo-semantic --parallel 4
DYNAMO_HOST_BINARY=$PWD/build/dynamo-host \
DYNAMO_SEMANTIC_BINARY=$PWD/build/dynamo-semantic \
  python3 host/tests/fuzz_inputs.py --per-class 3 --corpus /tmp/fuzz-corpus

# fuzz harness over sanitizer builds of the parsers
DYNAMO_HOST_BINARY=$PWD/build-san/dynamo-host \
DYNAMO_SEMANTIC_BINARY=$PWD/build-san/dynamo-semantic \
  python3 host/tests/fuzz_inputs.py --per-class 2 \
    --cxx-flags "-fsanitize=address,undefined -fno-omit-frame-pointer" \
    --corpus /tmp/fuzz-corpus-san
```

CTest registration is in `pending-cmake/randomized_differential.cmake`
(headers only, no `ldynamo`, 120 s timeout). `fuzz_inputs.py` needs built
binaries and is not registered as a CTest target.

## 6. What this does not establish

* Passing the differential test does **not** prove `sem::eval` correct, or
  equivalent to the oracle, at any width.
* It does not cover widths 1–8 (exhaustive elsewhere) or stateful operations
  (only the table probes).
* Passing the fuzz harness does not prove the parsers robust; it samples a
  fixed set of mutation classes from six seeds.
* A `known-divergence` entry is a recorded defect, not an accepted behaviour.
  `RESOLVED` is reported when it disappears, so the table cannot quietly rot.
  After the completion round all three were fixed, and the entries were
  promoted to `expected-agree` so that a regression now **fails** the run
  instead of being reported as a reproduced divergence.
* No solver was used; nothing here is a `proved` verdict.
