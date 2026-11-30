# Rewrite proofs and the proof-status contract

Cephyr's FactIR layer rewrites a small, fixed set of MIR identities. Every
applied rewrite is gated on a machine-checked proof: Satie is asked for a
counterexample to the *negated* identity, bit-blasted at the exact operand
width. The rewrite fires only when that query is `UNSAT`.

This document defines the status vocabulary, the widths and operations that are
actually covered, and the exact boundary of the claim. It is deliberately
narrow: nothing here is a whole-program correctness statement.

## 1. Status vocabulary

| Status | Meaning | May the rewrite fire? |
| --- | --- | --- |
| **proved** | The negated identity is `UNSAT` for **every** assignment of the operands at the stated width. This is an exhaustive statement, not a sample. | Yes |
| **disproved** | The negated identity is `SAT`: a concrete counterexample exists, and it is a genuine refutation of the identity at that width. | No |
| **unknown** | The solver returned `UNKNOWN`: the conflict budget was exhausted, the solver gave up, or the obligation contained a construct that is not modelled. | **No** |
| **trusted** | The fact or rewrite is asserted without a discharged obligation (for example a hand-written hint, an external plugin result, or a value read from a serialised database). | Only where the consumer explicitly opts in |

### The rules

1. **Only `UNSAT` is a proof.** `counts_as_proved()` in
   `tests/factir_proof.cpp` is exactly `status == UNSAT`. Nothing else is
   accepted.
2. **`UNKNOWN` is never success.** An exhausted budget is a statement about the
   search, not about the identity. It is reported as unproved and the rewrite
   does not fire. This is exercised directly: `xor_cancel_i64` is `UNKNOWN`
   under a 256-conflict budget and `proved` under 4096, and the test asserts
   that the tight-budget answer is not counted as a proof.
3. **A timeout is not a proof.** There is no path that maps `UNKNOWN` or a
   solver error to `proved`.
4. **`disproved` is a real refutation.** For `mul_four_is_shl_three_i64` the
   test reads the model back out of the solver and re-checks the witness with
   ordinary integer arithmetic (`x = UINT64_MAX`, `x*4 = 0xFFFFFFFFFFFFFFFC`,
   `x<<3 = 0xFFFFFFFFFFFFFFF8`). A `SAT` verdict whose model does not actually
   refute the identity is a test failure.
5. **Fail closed.** Any status value outside the three known ones is treated as
   `unknown`.

`Result::matches()` in `FactIR.hpp` applies the same discipline to cached
results: a result whose budget was exceeded never matches, so a truncated
analysis can never be reused as if it were complete.

## 2. What is actually proved

### 2.1 Identities discharged by the test harness

`tests/factir_proof.cpp` builds each obligation with the Satie Tseitin encoder
and solves it with a conflict budget. All of the following are `proved`
(exhaustively `UNSAT`) at **every** width listed:

| Identity | Widths |
| --- | --- |
| `(x & M) \| (x & ~M) == x` (`M` = `0xff`, or `0x0f` at width 8) | 8, 16, 32, 64 |
| `(x ^ y) ^ y == x` | 8, 16, 32, 64 |
| `(x << 1) == (x + x)` | 8, 16, 32, 64 |
| `(x * 4) == (x << 2)` | 8, 16, 32, 64 |

Plus the identities already used by the FactIR pass itself:

| Identity | Width | Status |
| --- | --- | --- |
| `x + 0 == x` (modular, carry dropped) | 64 | proved |
| `x + 1 == x` | 64 | disproved |
| `eq(eq(x,0),0) == x` when the high 63 bits of `x` are zero | 64 | proved |
| `eq(eq(x,0),0) == x` when they are not | 64 | disproved |

### 2.2 Identities that must not be proved

| Identity | Width | Status | Note |
| --- | --- | --- | --- |
| `(x * 4) == (x << 3)` | 64 | disproved | near-miss of a true rule; `SAT` with a checked witness |
| `(x \| 0xff) == x` | 16 | disproved | `SAT` |
| `(x * 4) == (x << 2)` with a 1-conflict budget | 64 | unknown | budget exhausted, reported unproved |

### 2.3 What the compiler itself applies

The FactIR rewrite pass (`FactIR.hpp`, `run()`) applies only two identities, and
only after the corresponding obligation is `UNSAT`:

- `add x, 0 -> copy x` for native `i64` wrapping addition where the zero operand
  is established by a same-block `const 0` or a chain of zero-preserving copies
  and integer conversions of one.
- `eq(eq(x,0),0) -> copy x` when known bits prove `x` is either 0 or 1. Without
  that guard a nonzero input such as 2 would produce the wrong value.

After rewriting, the edited MIR is re-verified (`cephyr_visit_mir`), and the
fact relations are recomputed from the rewritten text. The SMT-LIB side file
records one obligation and one solver result per applicable identity.

## 3. Supported widths and operations

- **Widths.** Bit-blasted obligations are built at 8, 16, 32 and 64 bits. The
  compiler-facing FactIR identities and the known-bits analysis are `i64`
  only; narrower widths appear in the proof harness to demonstrate that the
  identities are width-generic, not to claim narrower code generation.
- **Operations modelled in obligations:** bitwise `and`, `or`, `xor`, `not`;
  modular (wrapping) `add` with the carry out dropped; logical left shift by a
  compile-time amount; multiply by a compile-time constant via shift-and-add.
- **Operations modelled by the known-bits analysis**
  (`function_known_bits`): `const`, `copy`, `and`, `or`, `xor`, `shl`, `lshr`,
  `trunc`, `zext`, `sext`, `eq`, `slt`, `ult`, and the unsigned narrow loads
  `load_u8` / `load_u16` / `load_u32`. Block parameters intersect masks across
  **all** predecessor edges, including backedges.
- **Operations deliberately not modelled:** checked arithmetic, division,
  remainder, floating point, calls, memory stores, and anything else not listed
  above. These produce "unknown" bits, never a guessed value.

## 4. The exact boundary of the claim

What is proved:

- an individual identity, at a stated width, over **all** operand values, with
  modular bit-vector semantics.
- that the two FactIR rewrites preserve the value of the rewritten instruction
  under the stated guard.

What is **not** proved, and must not be inferred:

- **No whole-program claim.** Nothing here says a compiled program is correct,
  that a pass sequence is semantics-preserving end to end, or that the
  translation unit as a whole refines its source.
- **No memory or aliasing reasoning.** Loads and stores are not modelled; the
  dependency relations are SSA value flow within one function, not alias
  analysis and not an interprocedural closure.
- **No concurrency, floating-point or checked-arithmetic reasoning.**
- **No claim about the Archon backend's own lowering.** The backend
  independently replays SSA bit transfers and uses only bits confirmed by both
  analyses, but that is a consistency check, not a proof of the emitted
  machine code.
- **No completeness claim for the analyses.** Known bits and the Datalog
  relations are bounded and may return less information than is true. Losing
  precision is always allowed; gaining unsound precision is not.
- **No claim that every rewrite candidate is proved.** A candidate whose
  obligation is `SAT` or `UNKNOWN` is simply not applied.

Budget exhaustion at the Datalog layer discards partial hints entirely: no
facts are exported or consumed. The independently proved MIR rewrite can still
apply in that case, because its obligation is separate and already discharged.

## 5. Reproducing the evidence

```sh
cmake -S cornerstone/Cephyr -B <build> -DCMAKE_BUILD_TYPE=Release \
  -DLIBSTONE_BUILD_TESTS=ON
cmake --build <build> --target cephyr-factir-proof-test -j4
ctest --test-dir <build> -R 'factir|proof' --output-on-failure
```

The test prints one line per identity with its status, then a summary of the
form `proof status: proved=N disproved=N unknown=N`. It exits non-zero if any
identity lands on a status other than the expected one, or if any non-`UNSAT`
answer is ever counted as proved.
