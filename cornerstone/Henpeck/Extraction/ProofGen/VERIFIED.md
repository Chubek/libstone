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
are retained only for consumers, with a byte cap; a linear chain needs no
saved snapshots. `compose_verified(expected, first, second)` grafts the
second certificate's source onto the selected node of the first DAG. It checks
both premises, requires exact intermediate program identity (including every
function signature and body), rebases the parents and rewrite ranges, and
checks the composed DAG under the supplied limits. Limits also bound pass and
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
natural recursion, and strictly positive nested and mutual datatypes.

The replay checker implements a fixed set of semantic rules:

- Exact closed primitive folding using arbitrary-precision integers and explicit
  unsigned 64-bit modular arithmetic. Shifts of at least 64 produce zero.
- Projection from a pair and rebuilding a pair from the two projections of
  the same expression (pair eta). Selection from a known conditional, equal
  branches, and `if b then true else false` reduce directly.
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
and each local witness. HPV1 uses length-prefixed fields with canonical unsigned
decimal lengths and counts. The two HPIR1 fields are followed by the pass count,
then `(kind, parent, begin, end)` per pass, then the step count and
`(function, rule, path length, child indices...)` per step. Pair eta and
Boolean conditional append rule tags 12 and 13; earlier readers reject these
tags. Parsing checks finite shape, not whether a rule applies on a given
branch. The caller must pin the expected source; replay alone
is not an authenticity signature. Alternative valid proofs of the same
equivalence may differ in bytes.

The semantic rules are trusted code in the replay checker. Under environments
assigning well-typed values to the free variables, primitive rules follow
from the three numeric domains and Boolean truth tables. The let, beta, and
inline rules use the simultaneous substitution lemma: replacing a free
variable by its argument expression denotes extending the environment with
that argument's value. Renaming is applied only in the binder's scope (never
the bound value of a let); globally fresh names cannot capture free names in
arguments. For named calls, the callee environment initially contains only
its parameters. Match and fold instantiate the selected branch with its
fields; a fold also supplies the folds of the immediate recursive fields,
each in the original environment. The natural recursion rules are its two
defining equations, with the original predecessor supplied to the step.
The IR typing rules give total, pure denotations by structural recursion and
acyclic named calls. Thus discarding or repeating a subexpression preserves
values. Typed expression contexts preserve local equality by congruence;
induction on the acyclic call graph extends this to all named functions.
Transitivity along each parent path gives the DAG result.

This argument and the C++ implementation have not been mechanized in the logical
kernel. The equivalence is pure denotation; resource consumption, allocation,
evaluation fuel, and compiler running time need not be preserved. In particular,
a resource-limited interpretation may fail before or after a valid rewrite.
Backends and foreign code require their own correctness argument; accepting a
transformation certificate is not a theorem about arbitrary native code.

## Certified scalar CFG/SSA lowering

```cpp
auto opt = compile_verified(p);
auto graph = lower_verified_ssa(opt.output);
auto imported = deserialize_ssa(serialize_ssa(graph));
if (!replay_verified_ssa(p, opt, imported))
    throw Error("untrusted scalar SSA evidence");
```

The scalar profile lowers the entry and expands named calls reached by its
syntax. It supports Unit, Bool, Nat, Int and BV64 parameters and results,
scalar literals and primitives, variables, lexical lets, acyclic named calls,
and conditionals. It rejects reachable higher-order, product, datatype, and
structural recursion expressions. Each `if` branches on a Bool and both
arms jump to one join with a single argument; the join's block parameter is
the SSA value of the `if`. The checker reads the proposed graph directly and
does not call the lowering emitter. It accepts independent choices of block
numbering (with block 0 as entry) and value IDs. Both arms, every instruction,
and every block are accounted for. It rejects reuse of a block or value ID,
wrong operands or primitive, values escaped from a sibling arm, incorrect
or ill-typed joins, loops, and unclaimed code.

The checking invariant is that the lexical environment names available SSA
definitions with the values of the corresponding source variables. Literals
and primitives extend the invariant, a let rebinds a local name, and a call
checks its body with just the passed arguments. A conditional checks both
arms with the same incoming environment. Its result definition is the join
parameter, which receives the selected arm's checked result; arm-local
definitions cannot enter the outgoing environment. The return must use the
matched root result. Induction on this syntax-directed checking establishes
equal returned scalar values for every well-typed entry argument list.

`HPSSA1` is an untrusted deterministic graph format using the same
length-prefixed fields as HPV1. The block count is followed by each block's
parameter count and `(value ID, Ty tag)` parameters, instruction count and
`(result ID, Ty tag, Op tag, text, operand count, operand IDs...)`
instructions, and terminator `(kind, value ID, successor IDs...)`. Return,
jump and branch have kind tags 0, 1 and 2, respectively, and exactly that
number of successors in the wire. A branch lists true then false; a jump
passes the named value to the destination parameter. Value and block IDs are
bounded by the node limit, and the encoding is bounded by the byte limit.
Deserialization does not authorize graph execution. The caller supplies the
source to replay; `evaluate_ssa` also replays before running the graph.

The memory model is an immutable map from executed SSA definitions to
scalar values. A block entry binds its parameters once; reads refer only to
dominating definitions along the executed path. This storage is private to
the evaluator. The only modeled observation is the returned value: there
are no addresses, heap reads or writes, aliasing, traps, external calls,
concurrency, or observable allocation. Effects, mutable memory, loops, and
machine lowering require additional semantics and preservation rules. This
profile does not certify imperative language output or MLVM/native code.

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

`accumulating_compiler_example()` keeps the same compiler and signature but
checks a second law with different source/target evaluators:

```
Pi s : PGSource. Pi seed : Nat.
    Id Nat (evalCodeFrom (compile s) seed) (evalSourceFrom s seed)
```

Both evaluators thread a natural accumulator; the base returns `seed`, and
each increment invokes its continuation on `succ seed`. The induction step
specializes the universally quantified induction hypothesis at `succ seed`.
`replay_accumulating_compiler_example` checks this exact law and compiler.
The accumulator is an explicit value, independent of any heap or I/O model.

## Status and validation

| Scope | Status |
|---|---|
| FHI1 compiler preservation at zero and arbitrary accumulator | VERIFIED in the FHI1 model |
| Typed rewrite DAG replay and sequential proof composition | IMPLEMENTED; C++ checker and rule argument above |
| Scalar CFG/SSA lowering, graph replay, and composition with rewrites | IMPLEMENTED; C++ checker and invariant above |
| General CFG/SSA lowering for all HPIR1 | PARTIAL; scalar profile only |
| Static-offset word memory effects and native preservation (separate HPMEM1 profile) | CHECKED-MACHINE, see [ADVANCED.md](ADVANCED.md) |
| General mutable memory, external effects and arbitrary machine programs | NOT IMPLEMENTED |

The trusted implementation for the rewrite/SSA claims is the HPIR1 typing
and scope checker, canonical literal representation and integer arithmetic,
the local rewrite rules, and the SSA checker and semantics above. The
FHI1 claims additionally depend on the independent inductive checker and
the explicitly pinned family signature, terms and laws. The optimizer,
stage graph producer and SSA emitter supply evidence but do not admit it.

Run `ctest --test-dir <build> -R '^henpeck\.proofgen\.verified$'
--output-on-failure` after building `hp_proofgen_verified`. The tests include
fixed arithmetic boundary oracles, interpreter comparisons, an independently
authored SSA graph with independent input/output cases, and rejected wire,
binding, intermediate, control-flow and resource-limit cases. These tests
are validation of the implementation, separate from the FHI1 theorems.
