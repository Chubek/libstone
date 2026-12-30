# Verified compilation and compiler synthesis

ProofGen addresses two distinct obligations.

1. **Proof-producing optimization:** a checked, pure, typed HPIR1 program is
   rewritten by local semantic rules. Every step has an explicit replay witness
   `(function index, expression path, rewrite rule)`. A replay verifier starts
   from the caller's *expected* program, derives the replacement itself, checks
   the whole resulting program, and compares the final program exactly.
2. **Constructive verified compilers:** a compiler can itself be a checked
   logical term together with a semantic-preservation theorem. It can be
   extracted as an ordinary executable program using the constructive extractor.

Neither obligation is satisfied merely by a test run.

## Pass SDK

```cpp
#include "Extraction/ProofGen/Verified.hpp"
using namespace Henpeck::proofgen;

// p is a checked HPIR1 Program.
auto artifact = compile_verified(p);
auto wire = serialize_verified(artifact);      // HPV1
auto imported = deserialize_verified(wire);
if (!replay_verified(p, imported))
    throw Error("untrusted optimization evidence");
auto optimized = imported.output;
```

The optimizer's default pipeline runs scalar folding/algebraic identities,
product projection, control reduction, beta/let substitution, constructor
destruction, and structural recursion unfolding. It repeats up to the
configured round bound. Named-call inlining is opt-in:

```cpp
auto result = compile_verified(p, {},
    {PassKind::Inline, PassKind::Substitution, PassKind::Scalars});
```

The pass DAG API accepts explicitly topologically ordered, single-parent stages.
The input is node 0, stage at index *i* produces node *i+1*, and the final stage
is the selected result. Earlier outputs may be reused:

```cpp
auto alternatives = compile_verified_dag(p, {
    {PassKind::Scalars, 0},       // node 1 takes the original input
    {PassKind::Control, 0},       // node 2 branches from the same input
    {PassKind::Scalars, 2},       // node 3 optimizes branch 2, selected result
});
```

Even a branch that is not selected must replay successfully. A parent must
precede its stage; there is no unchecked multi-parent merge. Earlier snapshots
are retained only for consumers, with a byte cap. Limits also bound pass and
rewrite counts, recursion unrolling, expression/type size, wire size, and work.
If a cap is exhausted during compilation, no successful artifact is returned.
Reaching the configured number of algorithmic rounds, or declining to unroll a
large known natural, can leave further optimizations unapplied; the certificate
establishes equivalence, not optimality.

## Rewrite semantics and trust

The typed verifier rejects recursive named calls, effectful operations, partial
primitives, nonexhaustive matches, and malformed binder scopes. It supports
mathematical Int and Nat (saturating natural subtraction), 64-bit wrapping
unsigned words, scalar equality, pairs, first-class functions, conditionals,
natural recursion, and direct strictly positive datatypes.

The replay checker implements a fixed set of semantic rules:

- Exact closed primitive folding using arbitrary-precision integers and explicit
  unsigned 64-bit modular arithmetic. Shifts of at least 64 produce zero.
- Projection from a pair; selection from a known conditional; equal branches.
- Capture-avoiding simultaneous substitution for lets, full beta reduction,
  and inlining acyclic calls. Locally bound variables are freshened, including
  branch and lambda binders; replacement free variables are never captured.
- Type-appropriate identities for exact arithmetic, word and Boolean operators.
- Case selection on a known constructor and structural fold reduction,
  constructing induction-result expressions for direct recursive fields.
- Natural recursion at zero and bounded known successors, preserving the
  predecessor index passed to the step function.

The scheduler selects locations and rule labels, but the checker independently
reconstructs the exact replacement and verifies typing. It never trusts a
supplied replacement, intermediate hash, success flag, or sampled equivalence.
The wire includes both full input and full output, ordered pass parent/ranges,
and each local witness. The caller must pin the expected source; replay alone
is not an authenticity signature. Alternative valid proofs of the same
equivalence may differ in bytes.

The semantic rules are trusted code in the replay checker. Their general
soundness and the C++ implementation have not been mechanized in the logical
kernel. The intended equivalence is pure denotation under mathematical
arithmetic and structural recursion; resource consumption, allocation,
evaluation fuel, and compiler running time need not be preserved. In particular,
a resource-limited interpretation may fail before or after a valid rewrite.
Backends and foreign code require their own correctness argument; accepting a
transformation certificate is not a theorem about arbitrary native code.

## A compiler checked by the FHI1 kernel

`VerifiedExample.hpp` constructs a two-language compiler and verifies it as an
actual dependent function, not an external C++ callback:

- Source: `PGZero | PGSucc PGSource`.
- Target: `PGHalt | PGAddOne PGCode`.
- Compiler: map zero to halt and every source successor to target add-one.
- Source/target semantics: the number of increments.

The FHI1 signature contains both direct inductive families. The compiler is a
structural eliminator. Its theorem is the universal identity

```
Pi s : PGSource.
    Id Nat (evalCode (compile s)) (evalSource s)
```

The proof uses structural induction and based identity elimination (J) to
transport equality through natural successor. The theorem type and compiler
term are pinned separately. Both serialized certificates originate from the
actual inductive checker and are checked again by
`replay_compiler_example`.

```cpp
#include "Extraction/ProofGen/VerifiedExample.hpp"
#include "Extraction/ProofGen/Constructive.hpp"
using namespace Henpeck::proofgen;

auto example = compiler_example();
if (!replay_compiler_example(example))
    throw Error("compiler theorem rejected");
auto extracted = extract_constructive(example.compiler);
auto optimized = compile_verified(extracted.program);
```

This proves preservation for every finite source term in that specific
language, not merely an enumerated set of trees. It exemplifies the
proof-directed compiler development workflow; it does not claim that all of
Henpeck or any external compiler is verified.
