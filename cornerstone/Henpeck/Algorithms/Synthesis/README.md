# CEGIS and SyGuS-style synthesis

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
- `Algorithms/Synthesis/DSLGen.hpp`: independent checked DSLGen materializer

A `Query` contains a grammar, typed free input variables, one distinct free
result metavariable, and a HOL judgment. Its assumptions describe the allowed
inputs, and its conclusion constrains the result. A `Grammar` has a start
nonterminal (matching the result sort) and typed productions. Productions
are literal/input leaves or supported unary/binary operators with child
nonterminals. The checker validates sorts, production arity, input references,
start productivity, distinct names and resource caps.

`parse_grammar` accepts a legacy grouped SyGuS grammar *excerpt*:
```smt2
((Expr Int (0 1 x y (+ Expr Expr) (- Expr Expr)))
 (Pred Bool (true false (<= Expr Expr) (= Expr Expr))))
```
The first declared nonterminal is the start. Supported sorts are Bool,
Int, `(_ BitVec W)` with explicit `(_ bvN W)` literals, and Henpeck's Nat
extension. Bare negative integer literals are accepted. Operator children
must be declared nonterminals; nested grammar templates can be expressed
using auxiliary nonterminals. The input declarations and semantic constraint
come from the Query API, not an SMT-LIB command parser. Syntax checking
and type/productivity validation are separate strata. This is not a full
SyGuS 1/2 or SMT-LIB parser.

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
2. Enumerate terms per nonterminal by exact expression height. Structural
   keys deduplicate derivations without conflating different nonterminals.
   The bounded grammar can express multiple typed mutually recursive
   nonterminals. Term/attempt/depth/bytes/candidate budgets are explicit.
3. For each start-sort candidate, independently reconstruct the constraint
   by capture-avoiding substitution and check grammar membership by
   derivation from its actual syntax.
4. Refute candidates on previously verified counterexamples before calling a
   prover. Otherwise search deterministic mixed-radix finite or sampled input
   valuations. The complete finite Bool/BV oracle is used when budgets permit.
   An optional `CounterexampleOracle` can propose other SAT/SMT valuations,
   including values outside the sample domain. Each returned valuation
   must give every declared variable a range-valid value, satisfy all
   assumptions, and falsify the original candidate constraint under exact
   reflective evaluation. Invalid or incomplete witness reports cannot
   prune. Axiomatic or intuitionistic theories do not use model pruning.
5. The configured LibProof tactic must produce an independently replayable
   certificate for the exact instantiated judgment. The default portfolio
   uses natural deduction, focused proof search, linear arithmetic,
   bit-blasting and finite reflection. A successful finite search result
   without a certificate is not success. Unknown, unsupported formulas,
   exhausted search and rejected certificates do not produce a theorem.
6. Replay again before exposing the candidate/certificate pair. The
   separately callable `verify` checker accepts neither a grammar violation
   nor a mismatched proof. `verify_counterexample` independently checks
   counterexamples supplied by external tools.

A `Result` contains status, optional checked candidate and certificate,
a bounded bank of reusable verified input valuations, and statistics
(generated, attempted, pruned, verified, rejected oracle models).
`SearchLimits` specifies grammar-height, total-term, production-application,
verifier-call and sample limits. `ResourceLimit` and `Unknown` do not mean
unrealizable: search is bounded. An external callback is not sandboxed.

## Checked DSLGen interoperation

`materialize(base, query, result, language, signature)` verifies the
original certificate and exact constructor signature, creates the existing
`CompiledLanguage` with that denotation, then uses a definitional equality
and EqMp to transport the proof into the extended theory and exact generated
constructor call. It replays the resulting law in the real DSLGen model.
The target emitter still lists its usual parser/translation correctness and
resource obligations. Supported DSLGen denotations are its existing
Bool/Int/Nat fragment; raw CEGIS supports bitvectors too.

## Boundaries and verification

No complete SMT-LIB parser, unbounded enumeration, unrestricted higher-order
or array synthesis, arbitrary symbolic constants, or general constructive
extraction. Infinite-domain sampling is incomplete and always needs a proof
to admit a candidate. The grammar fragment is deliberately finite-branching
and forbids arbitrary code evaluation. A proof producer's certificate must
replay in the caller's policy and foundation; only this replay establishes a
checked or axiom-dependent result.

The regression suite checks grammar validation and type rejection,
counterexample reuse, out-of-domain/different-claim/malformed proof
rejections, budget exhaustion, external model replay, separate Bool/Int/BV
grammars, exhaustive independent 3-bit XOR computation, actual DSLGen
evaluation, and transport of evidence into the generated theory.

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I firestone \
  cornerstone/Henpeck/Algorithms/Synthesis/test.cpp -o /tmp/hen-synthesis
/tmp/hen-synthesis
```
