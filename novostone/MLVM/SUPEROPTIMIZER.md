# Superoptimization

`MLVM::superoptimizer` exposes `mlvm_superopt_prove()` and
`mlvm_superopt_rewrite()` in `MLVM/optimization/superoptimizer.h`. The
implemented proof procedure exhaustively evaluates a finite wrapping
bit-vector domain. It checks at most 4,096 assignments and returns a concrete
counterexample if expressions differ. Candidate search covers constants,
existing subexpressions, and single operations over leaves and shift
immediates; only strictly cheaper, exhaustively checked candidates can be
returned as rewrites. The implementation uses additive operation costs.

This proof boundary covers pure wrapping arithmetic, bitwise operations and
logical shifts only. It has no SMT, equality-saturation, poison, floating-point
or memory proof path. The proof and optimization entry points explicitly
distinguish budget exhaustion from a completed check.

Candidate generation, cost ranking and semantic acceptance are separate
steps. Before installing a candidate, establish equivalence under the exact
source operation semantics and declared preconditions. For example, an
identity over wrapping bit vectors is not necessarily valid for a signed
operation with overflow poison, or for floating-point arithmetic with
NaNs and signed zeros.

For a bounded proof-backed pipeline, record the domain, width and solver or
enumeration budget. A counterexample rejects a candidate; an exhausted
budget or unsupported theory leaves the rewrite unproven. Counterexamples
should be replayable as inputs with concrete results for both expressions.

The adjacent typed solver library is `headstone/SMTLIB2` and its checked
capabilities are described in that project's `CONFORMANCE.md`. Executability
of a solver fragment is distinct from proof of the translation from MLVM IR
to that fragment. See [COMPLETION.md](COMPLETION.md) for supported optimizer
operations and proof scope in MLVM.

## Profile-guided block placement

`MLVM::ilkern` exports `mlvm_pgo_place()` from `MLVM/optimization/pgo.h`. It
imports version 1 advisory edge counts for a named, explicit CFG, validates
the entry, ordered successors and counted edges, and uses those weights to
chain hot blocks. It retains the original layout unless the weighted sum of
adjacent CFG edges increases. The optimizer preserves block records, branch
targets and the entry position; input instructions and metadata must be
layout-independent.

The test diamond improves the score from 100 to 160 and executes both branch
paths before and after placement. That is a layout objective, not a timing
result.

The PGO pipeline also supports a scalar executable subset of the explicit CFG:
one signed 64-bit argument, empty instruction bodies, explicit branches, and
returns of either the argument or a signed 64-bit literal.

1. `mlvm_pgo_train()` executes that CFG on a caller-supplied array of training
   inputs, counting transitions and enforcing a per-input step limit.
2. `mlvm_pgo_merge()` validates and sums compatible v1 edge-count profiles.
3. `mlvm_pgo_compile_amd64()` places the blocks using the merged profile and
   lowers that layout to AMD64 System V assembly. The emitter uses the next
   physical block as a fallthrough when legal and chooses the conditional
   branch polarity accordingly. Sandstone assembles an ELF64 relocatable
   object containing `mlvm_pgo_entry`.

The collector runs in the reference evaluator; emitted objects do not record
profiles themselves. Profile identity covers the named CFG and successor
order. There is no instruction-body fingerprint, sampling profiler, general
native IR lowering, or automatic opt-in through the CLI.
