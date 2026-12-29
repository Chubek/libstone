# HOL/IHOL proof scripts

## Disjunction case analysis

`cases h as leftName, rightName;` requires `h` to name a local hypothesis
`A || B`. It checks two subproofs in script order: first the current goal with
`leftName : A`, then the same goal with `rightName : B`. Both retain the
original hypotheses; the new names are local to their own subproofs. The
command also works in generated-language law scripts through the same proof
script elaborator.

```text
theory Choice : IHOL {
    theorem swap : forall p:Bool, forall q:Bool, (p || q) -> (q || p)
    proof {
        intro p; intro q; intro h;
        cases h as hp, hq;
        right; exact hp;
        left; exact hq;
    }
}
```

```sh
henpeck check --intuitionistic --out checked choice.hen
henpeck replay --no-classical checked/swap.fst checked/swap.fsp
```

The shared C++ `henpeck::DisjunctionCases` recipe in `Core/Disjunction.hpp`
builds the two candidate judgments. For original context `Γ` containing
`A || B`, result `C`, and branch proofs of `Γ,A ⊢ C` and `Γ,B ⊢ C`, it emits
`Assume` for `A || B`, then `OrElim` with the two branch proofs, then `Weaken`
to restore the exact original context. This last step matters when an
assumption discharged by `OrElim` was already in `Γ`. The recipe only emits
candidate nodes; the existing LibProof checker validates the exact root
judgment, theory identity, and axiom/classical policy. It requires no new
kernel rule, theorem representation, or FSP1 format. It is not a DTT feature.

`reflexivity;` emits `Refl` for identical sides and `Convert` for
definitionally equal sides (for example `always(3) = 0` after
`def always(n:Nat):Nat = 0;`). Conversion is bounded and replayed; it does not
search for propositional or arithmetic proofs.

| Surface | Status | Limits |
| --- | --- | --- |
| HOL/IHOL `cases` on a named local disjunction | IMPLEMENTED | Source/script depth and step limits, context and proof-node limits, kernel replay limits |
| HOL/IHOL `reflexivity` with definitional equality | IMPLEMENTED | Script conversion and kernel replay budgets |
| DTT named dependent case analysis | IMPLEMENTED | Exhaustive constructor methods and FHI1 replay |

Regression suites: `henpeck.session`, `henpeck.frontend`, `henpeck.malformed`,
`henpeck.chickenml.replay`, `henpeck.chickenml.sml`, `henpeck.chicken_cli`.

## Dependent constructor case analysis

The DTT source frontend supports named, exhaustive dependent cases (including
structural induction through recursive hypotheses), elaborated to the same
FHI1 eliminator as `elim`:

    theorem len : Nat =
      cases(Vec, one,
        motives(Vec:lam(n:Nat,lam(v:Vec(n),Nat))),
        branches(Cons:lam(n:Nat,lam(h:Nat,lam(t:Vec(n),lam(ih:Nat,succ(ih))))),
                 Nil:0));

Declare one motive per family and one method per constructor, in any order.
Missing, unknown and duplicate names are rejected during elaboration; method
types, indices, dependent results and recursive hypotheses are checked by the
FHI1 checker. Mutually recursive signatures use the same named maps. No new
eliminator or kernel rule is added, and artifacts still replay independently.

The equivalent binder shorthand infers the types from the family and
constructor signatures:

```
theorem len : Nat =
  cases(Vec, one,
    motives(Vec(n,v)=>Nat),
    branches(Cons(n,h,t,ih)=>succ(ih), Nil()=>0));
```

In a motive, name the indices followed by the value. In a branch, name the
constructor fields followed by their recursive hypotheses. Each name is local
to its motive or branch; omitted, extra, or duplicate binders are rejected.
