# CEGIS and SyGuS-style synthesis

For the general typed template SDK, joint SyGuS, cost evidence and reusable
plans, see [General synthesis](General.md). The remainder describes the
original scalar profile.

The pre-existing DSLGen enumerator searched terms from a flat set of seeds
and operators. This package provides a typed nonterminal grammar, independent
grammar-membership checking, layered enumeration, reusable counterexamples,
external model callbacks, exact certificate checking and a bridge to the
actual checked DSLGen generator.

## Public API

Headers and namespace:

- `Algorithms/Synthesis/Synthesis.hpp`:
  `henpeck::algorithms::synthesis`
- `Algorithms/Synthesis/GrammarText.hpp`: grouped SyGuS grammar excerpt parser
- `Algorithms/Synthesis/Sygus.hpp`: standalone SyGuS command parser
- `Algorithms/Synthesis/Exhaustive.hpp`: exhaustion and minimum-height evidence
- `Algorithms/Synthesis/DSLGen.hpp`: independent checked DSLGen materializer

A `Query` contains a grammar, typed free input variables, one distinct free
result metavariable, and a HOL judgment. Its assumptions describe the allowed
inputs, and its conclusion constrains the result. A `Grammar` has a start
nonterminal (matching the result sort) and typed productions. Productions
are literal/input leaves, same-sort nonterminal references (`Production::reference`),
or supported unary/binary operators with child nonterminals. The checker
validates sorts, production arity, input references, start productivity,
distinct names and resource caps. For a `Query` with a `FunctionTemplate`,
the grammar uses the template's formals. The judgment uses the query inputs
and typed application placeholders. The first application uses `Query::result`;
each application's arguments can refer to inputs and earlier applications.
Formal parameters have their own scope and may share names with inputs.
Assumptions use only the query inputs in both query profiles.

`parse_grammar` accepts a legacy grouped SyGuS grammar *excerpt*:
```smt2
((Expr Int (Atom (+ Expr Expr) (- Expr Expr) (- Atom)))
 (Atom Int (0 1 (- 2) x y)))
```
The first declared nonterminal is the start. Supported sorts are Bool,
Int, `(_ BitVec W)` with `(_ bvN W)`, `#b…` and `#x…` literals, and
Henpeck's Nat extension. Binary and hex literals must spell exactly the
declared width, including leading zeroes. Integers accept `(- N)` and
bare `-N`; `(- NT)` is unary negation. A bare production atom resolves
first to a declared input, then to a literal or a nonterminal reference.
Operator children must be declared nonterminals; auxiliary nonterminals can
express nested templates. Inputs and the semantic constraint come from the
Query API. `parse_grammar` checks the excerpt syntax; `CheckedGrammar`
checks references, types and productivity.

## Executable example

```cpp
namespace p = Firestone::proof;
namespace s = henpeck::algorithms::synthesis;
p::Theory theory;
auto I=p::Type::integer();
auto x=p::Term::free("x",I),y=p::Term::free("y",I);
auto r=p::Term::free("result",I);
s::Query q{s::parse_grammar("((I Int (0 x y (+ I I))))",{x,y}),
  {x,y},r,{{},p::equal(r,p::binary(p::Op::Add,x,y))}};
auto result=s::cegis(theory,q);
if(!result.proof ||
   !s::verify(theory,q,*result.candidate,*result.proof))
    throw p::Error("synthesis did not produce checked evidence");
```

## Algorithm

1. Validate the complete query and grammar. Reject undeclared variables,
   mismatched productions, nonproductive starts and unsupported operators.
2. Enumerate terms per productive, start-reachable nonterminal by exact
   expression height. Literals and
   inputs are height one. An operator adds one to the maximum operand
   height. A reference contributes no height: a term admitted to its target
   also belongs to the referencing nonterminal. Propagate each term through
   reference edges until no new `(nonterminal, term)` pair appears. A cycle
   without a derivable leaf contributes no terms. At height `h`, apply
   operators only to tuples whose maximum operand height is `h - 1`.
   Structural keys deduplicate derivations within each nonterminal.
3. For each start-sort candidate, check grammar membership from its syntax
   and reconstruct the constraint by capture-avoiding substitution. For a
   function template, process application sites from inner to outer. Resolve
   earlier call placeholders in each argument, substitute the actual arguments
   simultaneously for the formals in the same candidate body, and substitute
   all instantiated bodies into the conclusion. This is the finite expansion
   of applying that one body at each site. Assumptions are preserved verbatim.
   The checker visits the same-sort reference closure at each term and
   recurses only on proper subterms for operator rules. These rules
   implement the grammar's least fixed point.
4. Refute candidates on previously verified counterexamples before calling a
   prover. Otherwise search deterministic mixed-radix input valuations, then
   ask Headstone SMTLIB2 for a model of the assumptions and negated conclusion.
   The default adapter supports normalized Bool/BV terms with Boolean
   connectives, equality, bit-vector arithmetic (including negation),
   bitwise operations, logical shifts and unsigned comparisons. Bit-vector
   widths are capped at 4096 and by the caller's bit budget. The adapter uses
   generated SMT names and maps values back to the original typed inputs.
    A separate witness-only QF_LIA path supports Bool/Int inputs, linear
    scalar terms, and Headstone's bounded top-level disjunction splitting.
    Outer conclusion negations are pushed through Boolean connectives to
    expose disjunctions; nested unsupported forms remain inconclusive.
    Binders, opaque constants, mixed BV/Int and Nat inputs are outside this model search.
   An optional `CounterexampleOracle` replaces Headstone and may propose
   valuations for other sorts, including values outside the sample domain.
   A returned valuation must give every declared variable a range-valid value, satisfy all
   assumptions, and falsify the original candidate constraint under exact
   reflective evaluation. Invalid or incomplete witness reports cannot
   prune. Therefore the solver and source-to-SMT translation are search
   heuristics; the replayed judgment at the concrete valuation justifies
   the refutation. Axiomatic or intuitionistic theories do not use model pruning.
   Headstone UNSAT, unknown, unsupported terms and solver limits supply no
   evidence and leave finite Bool/BV reflection and proof search available.
    Nat continues to use sampling and the existing verification paths.
5. The configured LibProof tactic proposes a certificate. The default
    portfolio uses natural deduction, focused proof search, linear arithmetic,
    replayable bit-blast refutations and finite reflection. CEGIS matches the claim to the exact
   instantiated judgment and derives the successful status from kernel
   replay under the caller's theory, policy and limits. The separate
   `verify` and `verify_counterexample` entry points reconstruct grammar
   membership and the judgment from the original query and candidate.

A `Result` contains status, optional checked candidate and certificate,
a bounded bank of reusable verified input valuations, and statistics
(`generated`, `attempted`, `pruned`, `verified`, `rejected_models`).
`SearchLimits` bounds grammar height, distinct `(nonterminal, term)` pairs,
operator applications, candidates admitted to oracle/verifier processing,
and samples per candidate. Reference propagation counts toward the term and
step budgets. Larger instantiated judgments receive larger solver slices;
every allocated verifier slice is charged against the same global search
budget. The BV model search charges its translation and backend work, with
at most 50,000 steps or one eighth of the remaining steps per attempt. The
scalar session path reserves at most 100,000 steps or one eighth of the
remaining budget; it charges the whole reserved slice and apportions the
backend per-branch work cap conservatively. Script size and term count are
restricted before dispatch. Headstone's branch allocation and total elapsed
time are not hard byte or wall-clock limits; untrusted embeddings needing those
guarantees must impose external memory and time limits.
A surfaced verifier/replay limit is reported as `ResourceLimit`
if no checked candidate is found. Tactics can also return no certificate,
so `Unknown` leaves candidates unresolved. An external callback runs in the
caller process; its supplied limits do not sandbox it.

## Checked DSLGen interoperation

For a direct-result or function-template query, `materialize(base, query, result, language, signature)` verifies the
original certificate and exact constructor signature, creates the existing
`CompiledLanguage` with that denotation, then uses a definitional equality
and EqMp to transport the proof into the extended theory and exact generated
constructor call. It replays the resulting law in the real DSLGen model.
The target emitter still lists its usual parser/translation correctness and
resource obligations. Supported DSLGen denotations are its existing
Bool/Int/Nat fragment; raw CEGIS supports bitvectors too.

## Evidence and coverage

No complete SMT-LIB parser, unbounded enumeration, unrestricted higher-order
or array synthesis, arbitrary symbolic constants, or general constructive
extraction. Infinite-domain sampling is incomplete and always needs a proof
to admit a candidate. The grammar fragment is deliberately finite-branching
and forbids arbitrary code evaluation. A proof producer's certificate must
replay in the caller's policy and foundation; only this replay establishes a
checked or axiom-dependent result.

The portable proof artifact is the existing LibProof `FSP1` certificate.
Carry the query and candidate separately; use `verify` with the deserialized
certificate, original theory and desired policy. The synthesis package and
callbacks are search code. Checked claims rely on LibProof kernel replay,
including the checked rules used by the particular certificate. Filtering
on models relies on LibProof normalization and its exact scalar evaluator
in axiom-free classical HOL.

| Feature | Status |
|---|---|
| Typed grammar, cyclic references and bounded height enumeration | IMPLEMENTED |
| Exact scalar counterexample checks and FSP1 replay | IMPLEMENTED |
| Headstone Bool/BV and bounded scalar-disjunction model search | PARTIAL: supported fragments only; witness replay required |
| DSLGen materialization | IMPLEMENTED for the existing DSLGen fragment |
| Standalone single-function SyGuS, including nested and distinct call sites | IMPLEMENTED |
| Height-bounded infeasibility and minimum-height certificates; finite-grammar exhaustion | IMPLEMENTED |

The regression suite covers reference cycles, the exact-height frontier and
its budgets, scalar literal forms, rejected models and callback statuses,
replay with changed assumptions, exhaustive independent 3-bit XOR
evaluation, and DSLGen evaluation and proof transport. These are regression
checks for the supported fragment.

```sh
build=$(mktemp -d /tmp/opencode/henpeck-synthesis.XXXXXX)
cmake -S cornerstone/Henpeck -B "$build" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build" --target hp_algorithm_synthesis hp_test_synthesis_exhaustive hp_test_synthesis_general hp_test_sygus henpeck --parallel 2
ctest --test-dir "$build" -R '^henpeck\.(algorithm\.synthesis|synthesis_exhaustive|synthesis_general|sygus|synthesis_cli|synthesis_joint_cli)$' --output-on-failure
```

## Complete bounded search evidence and command input

`Exhaustive.hpp` independently enumerates the height-bounded term universe
with reference closure. `certify_exhaustive` produces either a refutation
table for every member within the height bound or a checked candidate together
with counterexamples for **every** strictly shallower term.
`check_exhaustive` reconstructs the full frontier, checks each witness
against the exact original specification and replays the optimum certificate.
For each operator with a nonempty frontier for every child, a child at the
height bound would produce a taller term. If none can do so and all aliases
are closed, the productive, start-reachable frontier is a fixed point of the
grammar rules. Disconnected generators and rules with unproductive children
cannot contribute to a start derivation and do not prevent finite exhaustion.
Otherwise exhaustion is explicitly height-bounded. The refutation table uses
supplied valuations, a bounded default sample for Int/Nat inputs, and the
existing finite oracle where applicable. A missing witness leaves the result
Unknown; reaching a resource cap yields ResourceLimit. No sample alone proves
a candidate. `ExhaustiveEvidence` also has a portable HSE1 representation in EvidenceWire.hpp. Frontier
storage is bounded per layer, and the witness table has a separate byte cap.

`Sygus.hpp` reads standalone single-function SyGuS command files, including
SyGuS 2 grammar predeclarations and legacy grouped grammars, declared variables,
multiple constraints, Boolean `ite` in constraints, and typed Bool/Int/BV
operators. `assume` is a Henpeck extension for explicit input preconditions;
it cannot contain synthesis calls. Actual arguments may be repeated,
permuted, compound, or contain other calls, subject to the sort, size and
depth limits. There are at most 64 formals, 64 input variables and 256
application occurrences. Multiple synthesis functions (supported separately by the joint frontend), nested grammar
productions, non-Boolean `ite` and additional SMT-LIB sorts or commands are
unsupported. The supported `set-logic` names are input markers; the profile
checks the actual sort and operator fragment.

    henpeck synth --height 3 --out checked-sum Stdlib/Synthesis.sl
    henpeck replay checked-sum/candidate.fst checked-sum/candidate.fsp

`candidate.txt` prints the body in the declared formal parameters. The FSP1
certificate proves the instantiated judgment in classical HOL; use `verify`
with the original query and typed body to recheck grammar membership and
the binding between the source and that judgment. Exit status 0 indicates
a checked candidate. A nonzero status can indicate an infeasible bound,
inconclusive search, a resource limit or an input error; the diagnostic
distinguishes them. `MINIMUM HEIGHT` refers to the candidate body before
inserting call arguments. It is not a machine-cost claim and is emitted only
after `check_exhaustive` succeeds.

## Simdette sampling

The shared sample_counterexample routine batches independent input valuations
in the original mixed-radix order. CEGIS, joint synthesis, native schedules
and scalar exhaustion use this routine. Simdette selects the batch width
for the compiler target. Boolean and BV1–32 expressions use unsigned 32-bit
lanes. Expressions containing BV33–64 use unsigned 64-bit lanes. Arithmetic
wraps at the expression's declared width. Boolean operations, equality,
unsigned comparisons, bitwise operations, addition, subtraction, negation
and multiplication are supported. Only active lanes participate in the
last batch. Shifts, wider words, Int/Nat, opaque constants, higher-order
terms and unsupported operations fall back to scalar sampling.

A positive lane is rechecked with LibProof's exact scalar evaluator before
pruning. Failure to find a counterexample proves nothing. Proof admission,
exhaustion replay and certificate formats are unchanged. Batch evaluation
charges the shared step budget for input construction and vector operations.
Resource-limit cutoffs can therefore differ between builds.

For a direct build from cornerstone/Henpeck use the same flags in every
translation unit of the program.

```sh
g++ -O2 -std=c++20 -DHENPECK_WITH_SIMDETTE=1 -I. -I../../firestone \
    -I../../headstone/SMTLIB2/include -I../../leadstone/Simdette/include \
    Tests/simd_sampler.cpp -o /tmp/opencode/hp-sampler
/tmp/opencode/hp-sampler
```

Omit the macro to use the scalar C++17 path. CMake propagates the macro,
include directory and C++20 requirement when enabled. No CPU-specific
instruction set is forced by the project.
