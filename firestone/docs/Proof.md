# LibProof: checked logical evidence

LibProof is the shared C++17 proof layer for Henpeck and other Libstone consumers.
It implements a versioned, simply typed natural-deduction kernel, a separate
predicative dependent type checker, independently replayable artifacts and a
proof-producing automation SDK. It is not a frontend for the Henpeck source
language. The HOL and DTT artifact formats deliberately cannot be interchanged.

## Build, embed and replay

From the repository root, build only LibProof (no solver or other compiler
component is required):

```sh
cmake -S firestone/libproof -B build/proof -DCMAKE_BUILD_TYPE=Debug
cmake --build build/proof --parallel
ctest --test-dir build/proof --output-on-failure
cmake --install build/proof --prefix "$HOME/.local"
```

The optional C ABI and CLI default to enabled. Use
`-DFIRESTONE_BUILD_PROOF_C=OFF` or `-DFIRESTONE_BUILD_PROOF_TOOLS=OFF` to omit
them. Enable `-DFIRESTONE_BUILD_PROOF_WEIGHSTONE_TESTS=ON` to compile the C++20
Weighstone source-tree bridge against the vendored Boost headers. The trusted
C++17 checker otherwise has no external dependency.

In a standalone installed consumer:

```cmake
find_package(FirestoneProof 0.1 CONFIG REQUIRED COMPONENTS proof)
target_link_libraries(my_frontend PRIVATE Firestone::proof)
```

The ordinary Firestone package also exports `Firestone::proof` and, when built,
`Firestone::proof_c`. The latter is a shared native C library, not part of the
header-only aggregate. The exported header is `<libproof/proof_c.h>`.

A minimal C++ client:

```cpp
#include <libproof/LibProof.hpp>
#include <fstream>
#include <iostream>

int main() {
    using namespace Firestone::proof;
    Theory theory;
    auto p = Term::free("p", Type::boolean());
    Judgment goal{{}, implies(p, p)};

    ProofState state(theory, goal);
    auto child = state.intro(0);
    if (!state.apply(child, auto_tactic())) return 1;
    auto cert = state.finish();
    if (!cert) return 1;

    auto checked = Kernel().check(theory, *cert);
    if (!checked) return 1;
    std::cout << print(checked.theorem->judgment()) << '\n';
    std::ofstream("logic.fst", std::ios::binary) << serialize_theory(theory);
    std::ofstream("identity.fsp", std::ios::binary) << serialize(*cert);
}
```

The independent command-line checker reconstructs the theory, parses the
untrusted artifact and replays every inference:

```sh
hencheck logic.fst identity.fsp
hencheck --no-classical logic.fst identity.fsp
hencheck --allow-axiom MyTheory.assumption logic.fst proof.fsp
hencheck --dtt identity.fsd
```

An exit status of zero means replay succeeded under the supplied foundation and
axiom policy. The output distinguishes `CHECKED` from `AXIOM_DEPENDENT`; denial,
bad certificates, unsupported inferences and exhausted limits do not admit
theorem handles. The CLI has no solver subprocess, plugin loader or tactic
execution. An axiom-free result is relative to the versioned built-in rules and
the concrete theory signature, not a proof of the C++ implementation itself.

## Trusted boundary and foundation

`Firestone::proof::Theory` is a functional snapshot: adding a sort, constant,
closed definition or explicitly named axiom returns a new value. The exact
canonical identity includes the foundation identifier, all sorts, constants,
definitions and axioms. No hash collision is relied on for admission. Definitions
are checked in the previous signature, so forward references, cycles and
undeclared free parameters cannot enter the delta normalizer. Named base sorts
are nonempty. Names and types identify free variables, while constants are a
distinct constructor; two free variables with the same spelling and different
types are different symbols. Quantifier and lambda binders use typed de Bruijn
indices, not source names. Substitution lifts terms under binders; scope and type
checks precede checking and follow each inference.

Classical v1 interprets Bool as two truth values, named types as nonempty sets,
arrow types as total functions, Int as mathematical integers, Nat as standard
natural numbers, BV(w) as unsigned residues modulo 2^w; BV shift counts at least
w yield zero. Equality is typed identity (including extensional function
equality); natural induction holds over Nat. The intuitionistic option admits
the constructive natural-deduction rules, but rejects excluded middle and
classical decision procedures. It is a restricted proof calculus, not a
complete intuitionistic higher-order decision procedure. The classical
foundation has no Hilbert choice operator or unrestricted type definition;
new axioms are explicit, closed, and denied by default. Function extensionality,
Boolean extensionality and natural induction are part of the stated foundation,
not external solver results.

The rules operate on finite **sets** of assumptions (exchange, contraction and
weakening are admissible). Let G and D denote contexts; union merges premise
contexts. Discharged assumptions are removed from the corresponding branch
only. A redundant assumption can be reinstated by explicit weakening.

| Rule | Premises and arguments | Result |
| --- | --- | --- |
| Assume, Weaken, Truth, FalseElim | proposition; judgment plus assumptions; none; false judgment plus target | assumption; enlarged context; true; target |
| ImpIntro, ImpElim | proof of q, argument p; p -> q and p | discharge p, prove p -> q; union, q |
| AndIntro, AndLeft, AndRight | p and q; p /\\ q | conjunction; selected conjunct |
| OrLeft, OrRight, OrElim | one branch and other proposition; p \\/ q and two proofs of same r | disjunction; union with p and q separately discharged |
| NotIntro, NotElim | false proof and p; !p and p | discharge p, !p; false |
| ExcludedMiddle | p, classical only | p \\/ !p |
| Refl, Sym, Trans | typed term; s=t; s=t and t=u | t=t; t=s; s=u |
| AppCong, AbsCong | f=g and x=y; s=t and fresh free x | f x=g y; lambda abstraction equality |
| EqMp, EqSubst | p=q and p; x=y and P(x), explicit predicate lambda | q; P(y) |
| Congruence | equal child terms plus exact nonbinder endpoints | equality with same operator, arity, types |
| Beta, Eta, Convert | lambda application; fresh x and function; two terms | corresponding beta/eta equality; equality after bounded beta/delta normalization |
| ForallIntro, ForallElim | proof and fresh x; universal and typed witness | universal abstraction; capture-avoiding instance |
| ExistsIntro, ExistsElim | instance, existential and witness; existential, branch and fresh variable | existential; branch result without escaping witness |
| Substitute | proof, distinct typed free variable/replacement pairs | simultaneous substitution in every assumption and conclusion |
| Definition, Axiom | declaration name, no premises | defining equation; policy-permitted axiom |
| NatInduction | P(0), forall n. P(n) -> P(succ n); motive lambda and fresh variable | forall n. P(n) |
| Finite, RUP, RAT, BitBlastRUP, Linear, Divisibility | claimed goal + assumptions and appropriate evidence; classical only | goal if independently verified |
| FunExt, BoolExt, QuantCong | pointwise universal equality; implications both ways; body equality with fresh variable and exact quantified endpoints | function equality; boolean equality; quantifier equality |

Freshness is checked structurally, including assumptions and escaping
existential variables. Quantifiers may bind functions (HOL); `FOL.hpp` checks a
first-order subset with applied named functions/predicates and no function
quantification or lambda. It does not silently reinterpret higher-order terms.

`Theorem` has no public constructor and holds immutable checked data.
`Kernel::check` checks the exact claimed judgment, not just the conclusion;
verifies the theory identity; checks backward-only proof references and rejects
unreachable nodes; checks rule-specific arity, payload, types, premises and side
conditions; and computes the transitive axiom provenance. No stored theorem
metadata, raw solver success, tactic callback, integer hash or e-class
representative is an authority. No serialized theorem handle is accepted.
An untrusted native library can violate process memory safety; native plugins
must be isolated in a separate process if untrusted. Kernels accept only their
candidate artifacts, not arbitrary trusted callbacks.

## Numerical and propositional certificates

- **Finite**: independently evaluates all assignments to Bool and bitvector
  atoms, using explicit width, wraparound, unsigned comparison, and logical
  shift semantics; ground exact Int/Nat computations are also supported.
  Unassigned Int/Nat variables and higher-order operators are unsupported.
  Exhausted enumeration budgets are not proofs. Counterexamples are to the
  reflected assumption/claim fragment. With declared theory axioms, a failing
  valuation is marked UNKNOWN, because the checker did not establish that it
  satisfies those axioms.
- **RUP**: reconstructs a deterministic Tseitin encoding of assumptions and
  negated conclusion. Nonpropositional boolean terms are opaque atoms, not
  arbitrarily assigned interpretations of their underlying theory. Clauses
  are checked by reverse unit propagation, ending in the empty clause. The
  generator uses bounded resolution elimination. LRAT hints and deletion,
  general Alethe/LFSC/SMT proofs are not accepted as RUP.
- **RAT**: addition-only resolution-asymmetric-tautology replay, using the
  first literal as pivot, independent RUP checks of all opposing resolvents,
  and a final empty clause. Clause deletion and external LRAT hint syntax
  are not implemented.
- **BitBlastRUP**: reconstructs a little-endian bit-vector circuit and
  Tseitin definitions for modular add/subtract/multiply/negation, bitwise
  operations, variable logical shifts and unsigned comparisons. Wide
  bitvector identities can be checked without enumerating every valuation.
  `bv_decide()` generates bounded RUP candidates and replays them.
- **Linear**: exact mathematical Int affine contradiction certificates.
  Normalize assumptions to rows e <= 0 in Term-key order; an equality yields
  e <= 0 followed by -e <= 0. Strict integer inequalities add 1. Append the
  complemented target comparison (or nothing if target is false). A vector
  of nonnegative integer weights must cancel every variable and leave a
  strictly positive constant. Other integer expressions may be opaque atoms;
  nonlinear products are not linearized. The checker uses LibBigNum and does
  not trust floating-point feasibility or bounds. `linarith()` generates
  candidate multipliers by bounded exact Fourier-Motzkin elimination.
- **Divisibility**: a signed linear combination of integer equalities in
  context order yields a row whose constant is not divisible by the gcd of
  all coefficients, or a nonzero constant with no coefficients. This proves
  false. It is stronger than real infeasibility for some integer problems but
  is not a general Presburger elimination procedure.

Example:

```cpp
auto x = Term::free("x", Type::integer());
auto y = Term::free("y", Type::integer());
auto le = [](Term a, Term b) { return binary(Op::Le, a, b); };
Judgment obligation{{le(x,y), le(y,integer(8))}, le(x,integer(8))};
auto evidence = run_tactic(linarith(), theory, obligation);
if (evidence) {
    auto replay = Kernel().check(theory, *evidence);
    // Only replay.theorem authorizes the conclusion under its assumptions.
}
```

The optional `<libproof/weighstone/Bridge.hpp>` consumes Weighstone CCINT
`certify_unsat` multipliers by constructing the same ordered affine rows.
Compile as C++20, link `Firestone::proof` plus `Weighstone::Weighstone`, and
call `weighstone_bridge::prove(theory, obligation)`. The original HOL
obligation is independently reconstructed and the received weights replayed
using LibBigNum; no CCINT verdict is admitted directly. The plugin API
`CertificateRegistry` supports analogous Wetstone/SMTLIB2/LibSynth bridges:
a provider receives a goal and returns an optional certificate, which is
accepted only for the original claim. Concrete Wetstone/PCC, CCAMR and Xtl
bindings or their native semantics are outside this patch.

## Automation and elaboration SDK

| Headers | Implemented API |
| --- | --- |
| Core, Symbol, Term, Binder, DeBruijn, Context, Substitution, Judgment | immutable typed syntax, shift, instantiate, abstract, simultaneous substitutions and structural judgments |
| Theory, TheoryEnvironment, DependencyGraph | functional extensions, import consistency, dependency ordering, version identity |
| Inference, ProofTerm, Certificate, Theorem, Kernel, CertificateChecker, Diagnostics, Serialization, Printer | proof DAG construction, trusted inference replay and canonical byte transport |
| HOL, FOL, Normalization, DefinitionalEquality, TypeChecker | typed conveniences, fragment checks, beta/delta reduction, typed equality |
| Arithmetic, Reflection, Resolution, BitBlast, LinearSearch, ExternalCertificate | exact independent numerical and logic certificate replay, candidate generation, plugin bridge |
| Metavariable, Unification, Elaborator | typed metavariables, occurs/scope checks, transactional structural unification, lexical resolution |
| ProofState, Tactic, Tacticals, ProofSearch | pending goals, intro, forall intro, split, choose, witness, exact, bounded search, first-success and restricted tactics |
| Congruence, Simplifier, Paramodulation, Induction | equality explanation paths with replayable proof edges; checked decreasing exact rewriting and selected-position Leibniz replacement; natural-induction assembly |
| TheoremIndex | theorem and proof lookup with search attributes, only after admission |
| Universe, DependentType, DTT, Inductive, Positivity, Termination | separate dependent calculus, Nat and Id eliminators, strict positivity preflight, size-change termination preflight |

`Elaborator::push` creates a fresh local whose identity is distinct from all
ordinary free variables, including variables created later with the same name
and type. Ordinary free variables remain identified by name and type. Copies
of a local retain its identity; `pop_bind` abstracts exactly that local. The
three-argument `push` overload remains available for compatibility, but its
avoid list is no longer needed or inspected. Local identities are process-local:
bind locals before exporting certificates. Serialization rejects terms still
containing locals, and the wire decoder does not accept local identities.
Independently loaded copies of this header-only library may have separate
identity counters; do not exchange live locals between isolated library copies.
`Elaborator::finish` (and `Metavariables::finalize`) reject any local remaining
after metavariable resolution. In-memory kernel replay also rejects locals in
claims and proof-node terms, so checked theorems cannot depend on transient
local identities. Theory validation and metavariable resolution still permit
locals while constructing a scope; resolve metavariables before binding when
their solutions contain that scope's locals.

Automation is intentionally incomplete. Higher-order unification, unrestricted
rewrite under binders, arbitrary inductive-family admission, arbitrary general
recursion, extraction correctness, complete general-purpose SMT solvers, and
solver-proof formats other than the listed ones are not claimed. A tactic
may produce an incorrect certificate, but the checker rejects it. A native
callback is not forcibly interrupted by checker budgets; isolate and supervise
untrusted producers independently.

## Separate DTT kernel

`Firestone::proof::dtt` implements predicative universes (`Type u : Type (u+1)`),
dependent Pi formation, annotated lambdas and applications, let, dependent
Sigma and projections, Nat with its dependent recursor, and identity types
with reflexivity and based J. Conversion is bounded beta/zeta/iota/projection
normalization. A universe product has level max(domain, codomain); there is
no universe cumulativity, impredicative Prop, Type:Type, conversion oracle, or
general recursion. Nat is the only recursive inductive family admitted in v1.
Preflight positivity and size-change checking return analysis results, not
permission to insert unchecked inductives or fixpoints.

```cpp
namespace dt = Firestone::proof::dtt;
auto id = dt::lam(dt::universe(0), dt::lam(dt::var(0), dt::var(0)));
auto type = dt::pi(dt::universe(0), dt::pi(dt::var(0), dt::var(1)));
auto checked = dt::Checker().check(id, type);
```

A checked DTT term is a different opaque type from a HOL theorem. No implicit
translation or logical equivalence between the foundations is assumed.
Dependent type checking is for closed terms with explicit annotations, not
a full elaborator with universe constraints or dependent metavariables.

## Wire contract (v1)

The API is byte-based, deterministic, and independent of address, symbol
table insertion order, locale and host word endianness. All unsigned
numbers are canonical decimal followed by semicolon. A field is canonical
decimal length followed by colon and exactly that many bytes. Term and type
keys themselves consist of a numeric tag and length-delimited fields;
fields include declared types and arity is reconstructed by constructors.
Symbols use a conservative ASCII identifier subset. Signed integers are
canonical decimal fields; no leading zeros, plus signs or negative zero.
The parser reconstructs canonical keys rather than trusting caller type tags
and rejects unknown tags, noncanonical contexts, invalid lengths, trailing
data and forward proof references.

- Theory: foundation magic `Firestone.HOL.classical.1;` or
  `Firestone.HOL.intuitionistic.1;`, followed by length-delimited counts and
  sorted tables of sorts, typed constants, definitions and axioms.
  Definitions are rebuilt in dependency order and reserialized for exact
  manifest comparison.
- HOL: `FSP1;`, version, exact theory identity field, DAG node count, root
  index, nodes in dependency order, then claimed judgment. Each node is
  rule tag, premise count and backward IDs, term count and fields, name
  field, clause count and literal fields, weights count and fields.
  A judgment is assumption count, strictly sorted term fields, conclusion.
- DTT: `FSD1;` and two fields containing the annotated dependent term and
  claimed type keys. Parsing then independently infers the type and checks
  conversion. Both wire families reject trailing data and cross-format replay.

Limits include steps, DAG/goal/table counts, input bytes, depth, exact integer
bits and finite assignments. Immutable structural syntax additionally has
hard key-size/depth limits. Exceeding bounded resources is not a theorem.
This format is intended for separate-process replay; it is not a
cryptographically signed distribution format.

## Regression and trust limitations

The tests exercise every HOL primitive, typed binders and capture avoidance,
eigenvariable failures, axiom policy and transitive provenance, structural
identity mismatch, wrong claims, unreachable/forward proof nodes, malformed
and truncated artifacts, SAT differential checks against finite truth tables,
small-width bitvector exhaustive comparisons and bitblast circuit differential checks, exact arithmetic and forged
multipliers, theorem index and tactic composition, DTT universes, dependent
pairs, recursion, identity elimination, and the independent C ABI/CLI.
The proof implementation is not itself mechanically verified. It is not a
production adversarial sandbox; impose operating-system resource limits on
independent checker processes for hostile or very large input.
