# Checked inductive families

The base LibProof FSD1 calculus remains unchanged in what it admits. Henpeck
introduces a separate, predicative **FHI1** extension, with exact signature
identity HIS1. An inductive term has no meaning detached from its signature.
In-memory CheckedTerm handles cannot be manufactured by clients. Certificates
include the actual signature, term and claimed type; check_serialized admits
the signature and rechecks every term, rather than trusting serialized handles.

## Profile and trust boundary

The inductive declaration package supports mutually recursive strictly
positive families at universe 0, indexed by zero to eight natural numbers.
Ordinary fields are closed FSD1 Type0 types. Direct recursive fields and
`Field::positive(type)` admit nested dependent products and positive function
codomains. Function domains and ordinary leaves of positive fields must be
family-free FSD1 Type0 expressions with free variables restricted to earlier
Nat telescope slots. Recursive family indices use zero, successor and prior
Nat slots, including Nat binders within positive fields. Every recursive
occurrence in a function domain is rejected.

The kernel derives the method telescope and iota rule. Branches receive
constructor fields followed by one induction hypothesis per recursive leaf,
left to right. Product paths project the child; a positive function binder
creates a lambda, with induction carried into its eventual family result.
This supports regular nested mutual containers and W-type-style branching.
`WellFounded.hpp` builds a recursor from checked indexed accessibility
witnesses for arbitrary FSD1-definable relations on Nat-coded states.
See [ProofGen advanced profiles](../Extraction/ProofGen/ADVANCED.md).

Universe-polymorphic and non-regular parameter-changing families, arbitrary
non-Nat dependent indices, coinduction, unrestricted fixpoints, and quotient
types remain outside the admitted profile. This is a bounded implementation,
not a formal proof of its own C++ kernel.

    #include "Inductives/Inductive.hpp"
    using namespace Henpeck::inductive;

    // Nat-indexed lists of Nat. In result indices, var(2) denotes the length.
    auto sig = Signature::admit({{"VecNat",1}}, {
      {"nil",0,{}, {dt::zero()}},
      {"cons",0,{Field::data(nat()),Field::data(nat()),
                 Field::recursive(0,{var(1)})},{dt::succ(var(2))}}
    });
    auto empty = construct(0);
    auto one = construct(1,{dt::zero(),dt::succ(dt::zero()),empty});
    auto checked = Checker(sig).check(one,family(0,{dt::succ(dt::zero())}));
    if (checked) {
        auto evidence = serialize(*checked.checked);
        auto replay = check_serialized(evidence);
        // replay must succeed independently of generators and plugins.
    }

All counts, arities, constructor indices, scopes, universes, artifact bytes
and conversion steps are checked or bounded. FSD1 rejects FHI1 artifacts,
and FHI1 rejects FSP1/HOL and FSD1 artifacts. A theorem from a different
signature must be rechecked; constructor ordinal equality alone is not
logical equivalence.

Use check_serialized_for(expected_signature, evidence) when the consumer
requires an exact prior signature; a successful replay in a different
signature does not satisfy this operation. It compares signature bytes
before decoding the signature or the term, then checks matching artifacts
under the caller's limits.

## Named cases in `.hdt` source

`cases(Family, scrutinee, motives(...), branches(...))` elaborates to the
same FHI1 eliminator as positional `elim`. Motives and branches can be listed
in any order; each family and constructor in the signature must occur exactly
once. Use `Name: expression` for an explicit method or `Name(binders) => body`
to omit its lambda annotations. These forms can be mixed:

```text
theory Vectors:DTT {
  family Vec(1);
  constructor Nil():Vec(0);
  constructor Cons(n:Nat,h:Nat,t:Vec(n)):Vec(succ(n));
  theorem size:pi(n:Nat,pi(v:Vec(n),Nat)) =
    lam(n:Nat,lam(v:Vec(n),
      cases(Vec,v,
        motives(Vec(i,x) => Nat),
        branches(Cons(i,h,t,ih) => succ(ih), Nil() => 0))));
}
```

In a motive, name each Nat index in declaration order, then the scrutinee.
In a branch, name each constructor field in declaration order, then each
recursive leaf's induction hypothesis in the same order, curried over
positive function binders. For a direct recursive field `x : F(i)`, that
hypothesis has type `P_F(i, x)`, including any
dependency on earlier fields and the surrounding context. An empty
constructor telescope uses `Name() => body`; an empty signature constructor
list uses `branches()`. Binder names must be distinct within their list
and may shadow outer names.

Elaboration turns the supplied binders into annotated lambdas using the
eliminator's telescope. The checker still verifies the motives, every branch
and the scrutinee. Its result has type `P_F(i, scrutinee)` for
`scrutinee : F(i)`. There is no implicit motive inference, wildcard matching,
index-based pruning of branches, or new proof rule. `henpeck dependent
--out DIR FILE.hdt` exports ordinary `.fhi` artifacts.
