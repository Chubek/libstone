# 02 — Trusted kernel and inference rules

## Judgment and foundation

Begin with an intuitionistic implicational fragment over well-scoped propositions, then implement an explicitly specified simply typed HOL kernel. Do not call the first fragment HOL. A judgment Γ ⊢ φ means every interpretation satisfying the assumptions Γ satisfies φ. The kernel represents finite contexts and typed terms under a declared theory.

Minimal rules (set contexts, structural rules admissible when implemented):

```text
                          phi ∈ Γ
Assume                    —————————
                          Γ ⊢ phi

                          Γ ∪ {p} ⊢ q
ImpIntro                  —————————————
                          Γ ⊢ p → q

                          Γ ⊢ p → q    Δ ⊢ p
ImpElim                   ————————————————————
                          Γ ∪ Δ ⊢ q

                          t : τ
Refl                      ——————————
                          ∅ ⊢ t =τ t

                          Γ ⊢ s = t
Sym                       ——————————
                          Γ ⊢ t = s

                          Γ ⊢ s = t    Δ ⊢ t = u
Trans                     ——————————————————————
                          Γ ∪ Δ ⊢ s = u

                          Γ ⊢ f = g    Δ ⊢ x = y
AppCong                   ——————————————————————
                          Γ ∪ Δ ⊢ f x = g y

                          Γ ⊢ t = u, x not free in Γ
AbsCong                   ————————————————————————
                          Γ ⊢ (λx. t) = (λx. u)

                          Γ ⊢ p =bool q    Δ ⊢ p
EqMp                      —————————————————————
                          Γ ∪ Δ ⊢ q
```

All rules check well-typing, same theory identity, valid contexts and exact equality of the shared term under the declared kernel equivalence. ImpIntro/ImpElim are natural-deduction rules for implication; decide whether primitive or derived in final HOL foundation and prove derived versions. Do not claim that this list alone axiomatizes complete classical HOL. Pin precise definitions and axioms for extensionality, choice, infinity and classical reasoning if supported. Quantifier introduction requires eigenvariable freshness; substitution must preserve scope and types.

## C++ boundary sketch

```cpp
namespace henpecked::kernel {
class Theorem {
  friend class Checker;
  // Private constructor; immutable shared representation.
  explicit Theorem(CheckedNode node);
public:
  const Judgment& judgment() const noexcept;
  const TheoryId& theory() const noexcept;
  const DependencySet& dependencies() const noexcept;
};
class Checker {
public:
  Expected<Theorem, KernelError> check(
      const TheorySnapshot&, const Certificate&, const Limits&) const;
};
}
```

A copy of a checked theorem must retain all provenance. Raw pointers, mutable term nodes, public constructors and arbitrary callbacks cannot produce valid privileged objects. Copying metadata out does not grant authority.

## Definitions and axioms

- Conservative constant definition: fresh typed constant, rhs well-typed and closed relative to allowed parameters, no self-reference and no undeclared free variables. Record defining equality.
- Type definitions: require a nonempty witness theorem for subset constructions in HOL; introduce representation/abstraction according to a formal rule, otherwise defer.
- Recursive definitions: require a checked well-founded recursion theorem or a permitted structural scheme. Reject circular self-justification.
- Axiom declarations are explicit and policy controlled. Theorems inherit transitive axiom provenance. Restricted checking may reject all user axioms.

## Soundness argument
Prove each inference preserves semantic validity by induction on a checked derivation, relative to the chosen foundation and any admitted axioms. The implementation then needs an invariant argument connecting concrete terms and the derivation checker to that formal model. This is not a machine-checked proof merely because it appears in the workbook.

### Lab
Implement Assume, ImpIntro, ImpElim first; construct P → P and composition (P → Q) → (Q → R) → P → R. Try proving Q from P alone and verify rejection. Extend with typed equality; reject ill-typed reflexivity and transitivity with mismatched endpoints. The included reference miniature supports the first lab only.
