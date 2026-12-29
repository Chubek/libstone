# Gröbner bases and polynomial identity certificates

The public C++17 header `Groebner.hpp` implements a sparse multivariate
polynomial ring over the exact rationals, using Firestone BigInt and reduced
fractions. Integers are embedded in Q; **integer-coefficient ideal membership
over Z is not the same problem** and is not claimed. Rings have 1–32 variables,
one of Lex, graded Lex, or graded reverse Lex monomial orders, and an explicit
degree limit. Monomials are exponent vectors and the sparse polynomial map
owns nonzero canonical coefficients.

* `variable`, `constant`, `term`, `sum`, `subtract`, `scale` and `product`
  give exact ring operations. Rational arithmetic reduces by gcd with
  positive denominators; multiplication cross-cancels before multiplying.
* `reduce` performs deterministic multivariate division, returning quotient
  polynomials and a normal-form remainder. `verify_division` reconstructs
  the exact identity, checks irreducibility, and checks the standard
  representation's leading-monomial bounds.
* `s_polynomial` computes the cross-scaled leading-term cancellation.
  `buchberger` covers all critical pairs, reduces S-polynomials, adds monic
  nonzero remainders and queues newly formed pairs. Its certificate records
  a representation of each basis element in the **original** generators.
  `reduce_basis` optionally produces the canonical reduced monic basis
  (fixed monomial order), retaining all original-input identities.
* `verify_basis` independently checks every original-input identity, zero
  reduction of each original generator, and all S-pairs by standard
  representation. This is Buchberger's criterion plus ideal equality, not
  a check of a solver's status. Verification is pinned to the original ring
  and generator vector.
* `membership` returns the exact identity
  `query = remainder + sum(combination_i * input_i)` and the member flag.
  `verify_membership` checks this identity independently. When the
  remainder is zero it proves membership directly; when the remainder is
  nonzero it also checks the basis and irreducibility, establishing
  nonmembership in the stated rational polynomial ideal.

No theorem handle or HOL axiom is emitted by this independent algebraic
calculus. Arbitrary polynomial expressions must be supplied in the sparse ring
representation; there is no parser or general CAS frontend in this version.
The implementation is a bounded Buchberger algorithm, not F4/F5, modular
reconstruction or a real-root solver. Pair counts, polynomial support,
coefficient bits, degree, basis/representation bytes and steps are bounded.
Resource exhaustion returns Unknown rather than an incomplete basis or
nonmembership verdict.

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I firestone \
  cornerstone/Henpeck/Algorithms/Groebner/test.cpp -o /tmp/groebner-test
/tmp/groebner-test
```

Tests include a nontrivial S-polynomial, canonical reduced basis under
generator reordering, exact integer and rational arithmetic, the zero and unit
ideals, forged generator representations, incomplete bases, false membership,
nonstandard reduction, basis replay, and independent fixed-seed evaluation
in point ideals across the three monomial orders.
