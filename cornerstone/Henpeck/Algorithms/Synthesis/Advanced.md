# Advanced synthesis

This layer extends Henpeck's [general synthesis SDK](General.md). It retains
the existing HOL proof kernel and the separate FHI1 inductive foundation.
All search results are checked by the appropriate kernel.

## Public headers

| Header | Functionality |
| --- | --- |
| InductiveSearch.hpp | Typed constructor grammar synthesis, structural folds, dependent goals and FHI1 replay |
| CostProgram.hpp | Portable signed arbitrary-precision, nonlinear, lexicographic objectives |
| NativeSearch.hpp | Native schedule generation, partial and custom schedules, checked specialization |
| Deepening.hpp | Resumable progressive bounded synthesis |
| X86Backend.hpp | Register-only System V x86-64 instruction selection, symbolic decoding, machine evidence |

The original APIs still accept the weighted AST cost model. The general
solver, prepared-schedule runner, and evidence replay also accept a callable
that maps a candidate and budget to a value with a strict total ordering.

## Recursive and indexed datatypes

The inductive synthesis API uses Henpeck's actual FHI1 calculus, not the
Church-encoded HOL approximations in SemanticModels.hpp.

A grammar category has a closed dependent type. A production is a closed
term or a typed function from the child category types to the result type.
The checker validates its full function type before search. Applications
are constructed using capture-avoiding substitution; each resulting term
is checked again. Recursive grammar categories generate bounded frontiers
of typed candidates. This includes first-order recursive and mutually
recursive families, indexed families with explicit typed productions, and
functions defined by the canonical inductive eliminator.

The constructor grammar helper derives rules for unindexed families and
uses supplied categories for ordinary fields. For example, a recursive
list may be synthesized as follows.

```cpp
namespace i = Henpeck::inductive;
namespace dt = Firestone::proof::dtt;
namespace s = henpeck::algorithms::synthesis::inductive;

auto sig = i::Signature::admit({{"List", 0}}, {
    {"nil", 0, {}, {}},
    {"cons", 0, {i::Field::data(dt::nat()), i::Field::recursive(0)}, {}}
});
auto grammar = s::constructor_grammar(sig, 0, {
    {"Nat", dt::nat(), {{dt::zero(), {}}, {dt::succ(dt::zero()), {}}}}
});
s::Plan plan(sig, grammar, 3);
auto result = s::solve(plan, {i::family(0), {}});
if (result.evidence)
    (void)s::replay(plan, {i::family(0), {}}, *result.evidence);
```

For recursive function synthesis, supply one motive per mutually recursive
family and categories of possible constructor methods. The fold_rule helper
derives the exact branch telescope using the inductive checker's rule,
then constructs a lambda template containing the eliminator. The
InductiveSearch test synthesizes a list-length function by choosing its base
and step methods, and checks its behavior on lists of multiple lengths.

The requested problem type may be a dependent Pi, Sigma or identity type.
A closed inhabitant of a dependent specification is verified by type
checking. Optional executable examples are checked using independently
constructed FHI1 identity proofs. Examples establish only those equations;
an open universal postcondition must be represented by the requested
dependent type. All evidence is pinned to the original signature, grammar,
height, expected type and equations. The candidate artifact itself is an
ordinary FHI1 certificate. No HOL theorem is inferred from FHI1 evidence.

Structural recursion is admitted by the original positive inductive
signature and recursor checker. The synthesis API does not introduce
unrestricted fixpoints, nested or higher-order positive inductive families,
arbitrary well-founded recursion, coinduction or impredicative polymorphism.

## Cost programs

HCP1 stores a canonical bounded stack program. The program can contain
multiple objective expressions, minimized in lexicographic order. Each
expression may use the following operations.

| Class | Operations |
| --- | --- |
| Features | Node count, maximum depth, operator occurrence count, named constant occurrence count, target count |
| Target selection | Entire candidate tuple or one indexed target |
| Numeric | Signed constants, addition, subtraction, multiplication, division, remainder, absolute value, negation, min, max |
| Conditional | Less-than, equality, selection |

Division and remainder follow LibProof's BigInt signed integer semantics.
Division by zero and malformed stacks are rejected. Numeric values are
arbitrary precision within the caller's bit budget. There are no floating
point rounding dependencies or hidden ranking tie-breakers. The cost
program's canonical wire representation can be stored alongside proof
evidence. The independent replayer uses the supplied HCP1 program to
recompute the exact cost of every relevant candidate. This supports
nonlinear and multi-objective optimization, including negative scores.

```cpp
namespace g = henpeck::algorithms::synthesis::general;
using O = g::CostOp;
// First minimize nodes * nodes, then depth.
g::CostProgram cost{{
    {{O::Nodes}, {O::Nodes}, {O::Mul}},
    {{O::Depth}}
}};
auto answer = g::solve(plan, problem, cost);
auto wire = g::serialize_cost(cost);
auto replayed = g::replay(plan, problem, g::deserialize_cost(wire), answer.evidence);
```

For completely custom objectives, pass any deterministic native callable
with signature `Score(const Candidate&, Firestone::proof::Budget&)` and
a strictly totally ordered value-type Score. It can return e.g. a BigInt,
a tuple, or a lexicographic vector. Replay must receive the same objective.
The caller is responsible for purity, termination, reproducibility, and
memory safety of native callbacks. Arbitrary host code cannot be certified
as deterministic or portable by the generic solver. HCP1 provides a
restricted deterministic alternative. An optimum remains a bounded claim,
and a verified candidate can survive an optimization resource limit without
claiming optimality.

## Native search specialization

`compile_schedule` specializes static tuple traversal and ordering against
the plan's bounded frontiers. Native code uses ordinal tuples into the
canonical frontiers, so an emitted artifact contains domain-specific search
order and a serialized, replayable cost program. `emit_native` produces
a C++17 header defining a reusable plan, schedule, cost model and synthesize
function. At query time the emitted function does not enumerate the product
or sort the candidate order. The plan is still reconstructed and validated
once when first used, and proof replay independently rebuilds the relevant
frontier for optimality claims.

The external schedule API accepts arbitrary native strategies as ordinal
tuples. Rows can be reordered or omitted, allowing custom search, heuristic
or deductive proposals. Each supplied tuple is validated against the
original plan and duplicate rows are rejected. A partial schedule can
admit a checked solution; it cannot establish a full-bound optimum or
exhaustion. Native callback code is still trusted for process safety.
This is static specialization of bounded candidate traversal, not an
automatic compiler for arbitrary general-purpose search algorithms.

```sh
henpeck synth-native --height 2 --out native Stdlib/JointSynthesis.sl
henpeck synth-native-replay --height 2 Stdlib/JointSynthesis.sl native/cost.hcp native/evidence.hge
```

The generated header's entry point is
`hp_synth_native::synthesize(problem)`. Link/compile it with the installed
Henpeck headers. Pass an additional positional argument to synth-native (after
the source file) to specify an existing HCP1 cost program; otherwise AST
node count is used. A generated header can be emitted even if the bounded
search has no checked solution.

Deepening.hpp additionally offers a stateful, incremental-horizon SDK:
call `advance(limits)` to check the next height. An unknown or bounded
infeasible result advances the horizon; a resource limit permits retry at
the same height with larger limits. Callers can stop or resume between
layers, and may supply no fixed final horizon. Each plan and search uses
explicit resource budgets; no assertion of termination, unbounded
infeasibility or global optimality follows from progressive search.

## Machine-code backend

The x86-64 backend selects real System V AMD64 instruction encodings for
pure BV64 functions with zero to six arguments and one BV64 return value.
The ABI argument registers are RDI, RSI, RDX, RCX, R8 and R9, with RAX for
the result. Only volatile scratch registers are written. Argument registers
are preserved. The encoder uses Sethi-Ullman register scheduling and rejects
register pressure exceeding the available scratch set.

Supported instructions are register MOV, immediate MOV (imm64), ADD, SUB,
two-operand IMUL, NEG, NOT, AND, OR, XOR, immediate SHL/SHR (counts 0–63),
and final RET. Integer operations are modulo 2^64. Variable shifts and
masked/out-of-range shifts are not admitted. Memory operands, jumps,
calls, extra prefixes, uninitialized registers, non-scratch writes, missing
returns and trailing bytes are rejected. The backend assumes a valid SysV
call/return environment, the declared formal arguments, and no observation
of clobbered volatile registers or flags.

The validator decodes the emitted bytes independently into a symbolic
register state and reconstructs the exact BV64 expression in RAX. The
candidate's equality to that decoded expression must replay in LibProof.
The combined synthesis verifier checks the original grammar and source
specification proof as well as each machine equality. This checks actual
machine bytes relative to the explicit interpreter of the supported ISA
subset. The handwritten decoder and proof kernel are trusted; their C++
implementations and the processor hardware are not themselves formally
verified. There is no verified general native compiler, memory/stack model,
branching, division, arbitrary-width integer lowering or complete ISA
semantics in this implementation.

```sh
henpeck synth-x86 --height 2 --out word Stdlib/WordSynthesis.sl
henpeck synth-x86-replay Stdlib/WordSynthesis.sl word/candidate.fsp word/machine.hxm word/machine.bin
```

The source grammar is filtered to the supported machine profile before
source proof search; a rejected machine candidate supplies no logical
refutation. HXM1 contains the exact raw byte sequence and an FSP1 equality
certificate. Replay compares the external binary with the HXM1 bytes, pins
the original SyGuS query, checks the source candidate proof, decodes the
instructions again, and checks translation equality. The output machine.bin
is a raw callable function body, not an ELF/PE/Mach-O executable.

## Tests

`Tests/synthesis_advanced.cpp` exercises nonlinear and native callback
costs, custom/partial schedules and generated C++ specialization, recursive
list synthesis, derived constructor grammars, indexed data, exact evidence
pinning and malformed evidence, all supported x86 operations, ABI register
mapping, source and machine proof composition, and tampered byte rejection.
On Unix x86-64 it additionally runs checked machine bytes in a read/execute
page and compares word results with host arithmetic.

The CMake build registers the new advanced suite and native/machine CLI
examples. A direct compiler invocation is also supported:

```sh
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I. -I../../firestone \
    -I../../headstone/SMTLIB2/include Tests/synthesis_advanced.cpp -o /tmp/opencode/henpeck-advanced
/tmp/opencode/henpeck-advanced
```
