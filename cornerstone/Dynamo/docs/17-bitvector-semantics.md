# 17 — Normative bit-vector and execution semantics (`dynamo.semantic-model/v1`)

Status: **normative** (corrective round, A00). This document is the authority
for `dynamo::sem::eval` in `host/include/dynamo/semantic.hpp`. Every separate
implementation (the fuzz second-engine, W03's independent oracle, the SMT
encoder) MUST implement this specification — **not** copy the canonical
evaluator, and **not** reproduce historical quirks. Regression vectors are in
`host/tests/semantic_vectors_test.cpp`.

## 1. Values and widths

A value is an unsigned bit pattern `bits` of `width` bits, `1 <= width <= 64`.
All results are reduced modulo `2^width` (masked). `mask_of(0) == 0` and
`mask_of(w>=64) == 2^64-1`. Signed interpretation is two's complement via
`sext_i64(bits, w)`.

## 2. Arithmetic and bitwise (modular, UB-free)

`add/sub/mul/and/or/xor` operate on operands masked to the operation width and
return the result masked to that width. No signed overflow occurs (the
implementation uses `uint64_t` wraparound then masks; no C++ UB). Operand width
for these ops is the node's `width`.

## 3. Comparisons (operate at the OPERAND width)

`eq/ne/ult/ule/ugt/uge/slt/sle/sgt/sge` compare the two operands at the
**operand width** `ow = max(arg0.width, arg1.width)` — NEVER at the result
width. (Historical defect: masking operands to the 1-bit predicate result width
made `eq_i32(2,4)` compare only the low bit and report *equal*.)

- Signed comparisons sign-extend both operands to 64 bits before comparing.
- The result is a predicate: bit `1` (true) or `0` (false), zero-extended to the
  node's declared result `width` (`1` for a boolean predicate).
- Regression: `eq_i32(2,4) == 0`; `slt_i32(-1,1) == 1`; `slt_i32(1,-1) == 0`;
  `ult_i32(0xFFFFFFFF,1) == 0`.

## 4. Conversions

- `zext`: keep the source's low bits, widen to the destination width (zeros in
  the high bits). `zext_i8_to_i16(0xFF) == 0x00FF`.
- `sext`: **genuine** sign extension from the source width to the destination
  width. `sext_i8_to_i16(-1) == 0xFFFF`, `sext_i8_to_i16(0x7F) == 0x007F`.
  (Historical defect: `sext` was a bare reinterpretation.)
- `trunc`: keep the low destination-width bits. `trunc_i16_to_i8(0x1234)==0x34`.
- `bitcast`: reinterpret the low destination-width bits (no numeric change).

## 5. Shifts (SATURATING shift amount)

Let `s` be the unsigned shift amount (right operand, taken as an unsigned
integer at its own width) and `w` the **shifted value's** width (the left
operand's width; for well-formed nodes this equals the node width).

- `shl(x,s)  = s >= w ? 0 : (x << s)`
- `lshr(x,s) = s >= w ? 0 : (x >> s)`
- `ashr(x,s) = s >= w ? (sign(x) ? all-ones : 0) : (sext64(x) >> s)`

Because `s < w <= 64` on the non-saturating branch, the C++ shift is always
defined (no shift-by-width UB). Regression: `shl8(1,8)==0`, `lshr8(0x80,8)==0`,
`ashr8(0x80,8)==0xFF`, `ashr8(0x80,7)==0xFF`.

The shift threshold must be derived from the shifted value's width, never from
the shift amount's width. Given a hand-built node whose result width differs
from the shifted value's width, the result is presented at the node width. This
rule exists because an earlier evaluator masked the amount to the node width, so
`shl` of `1` by `256` at width 8 yielded `1` instead of `0`.

## 6. Division and remainder

- `udiv/urem`: divisor `0` **traps**; otherwise unsigned.
- `sdiv/srem`: divisor `0` **traps**. Signed overflow `min_w / -1` is **defined
  by wraparound** (no UB, no trap): `sdiv -> min_w`, `srem -> 0`. This is a
  deliberate normative choice (two's-complement modular), documented so every
  engine and the SMT encoder agree. `min_w` is `-(2^(w-1))`.
- Regression: `udiv(_,0)` traps; `sdiv(min32,-1)==0x80000000` (defined);
  `srem(min32,-1)==0`.

## 7. Undefinedness, poison, traps, budget

- `Undef` and `Poison` evaluate to **undefined** (no bit pattern). Any operation
  consuming an undefined operand yields undefined — a parent MUST NOT
  manufacture a defined result from an undefined child. `freeze(x)` is the only
  operation that turns undefined into a defined value (it yields `0`). `freeze`
  MUST NOT launder a trap or budget exhaustion into a value: those are execution
  failures, not nondeterministic values, and remain sticky.
- A trap (`Trap`, division by zero) sets `MachineState.trapped` and yields
  undefined; once trapped, every later evaluation is undefined.
- `Seq` evaluates in order and returns the last value; a trap short-circuits.
- Budget: `MachineState.steps` is a **single shared counter** across nested
  expressions, parallel branches, calls and recursive state transitions. When
  `steps > max_steps`, `budget_exhausted` is set and every result is undefined.
  `max_call_depth` bounds recursion.
- `Call`: an undefined argument yields an undefined call; a missing operation or
  a null model yields undefined. `max_call_depth` bounds **recursion** and is
  checked against the active call depth (`MachineState.call_depth`), not against
  the AST depth; a deeply nested but non-recursive expression must still
  evaluate.

## 8. Machine state

- Memory (`MachineState.memory`) is **zero-initialized**: reading an unwritten
  address yields `0`. `store` of an undefined value does not commit.
- State slots (`MachineState.slots`) are **undefined until written**: reading an
  unwritten slot yields undefined (conservative). `StateWrite` of an undefined
  value does not commit.
- Addresses/values are masked to their declared widths before use as keys/values.

## 9. Parallel (simultaneous update)

`Parallel([c1..cn])`:

1. Each child is evaluated **exactly once**, against an **immutable pre-state
   snapshot** (`memory`/`slots` captured before any child runs). Children share
   the parent's step budget (their consumed steps are folded back cumulatively)
   and the parent's trap/budget flags.
2. Each child's writes are captured in a **write log** (an explicit record of
   committed writes), not inferred from a state diff. A diff cannot see a write
   whose value equals the snapshot value, which would silently drop a real
   write; the log records it. Several sequential writes to one location inside
   one child collapse to the last value (no self-conflict). Writes from a nested
   `Parallel` are logged when that construct commits, so an enclosing
   `Parallel` observes them.
3. **Conflict rule**: if two children write the same memory address or state
   slot to *different* values, the construct **traps** (`parallel write
   conflict`) and **no writes commit** (fail-closed). Identical values are not a
   conflict.
4. A **trapped child** traps the whole construct and commits **no** writes.
5. If any child result is undefined (and no trap), the construct yields
   undefined.
6. Otherwise all non-conflicting writes commit atomically and the construct
   yields the last child's value.

Regressions: independent writes to `x`,`y` commit; conflicting writes to the same
slot trap; a trapped child with a sibling write commits nothing; a tiny shared
budget across several children sets `budget_exhausted`.

## 10. Truth conditions for downstream engines

`proved`/`certified` require a discharged obligation or a sound fast path;
bounded/differential execution is **evidence**, never universal equivalence.
Every normalization/rewrite rule must carry an explicit obligation and a
documented domain of applicability; effectful/undefined subtrees are not
reordered or eliminated.
