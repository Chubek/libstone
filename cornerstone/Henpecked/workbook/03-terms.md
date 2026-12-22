# 03 — Terms, binders and type operations

HOL types: Bool, type variables, function arrow, named constructors with fixed arity, later declared data constructors. Universe levels are DTT-specific; do not smuggle value-dependent types into HOL.

Canonical typed term grammar:
```text
Type ::= Bool | TyVar(id) | TyCon(id, Type*) | Arrow(Type, Type)
Term ::= BVar(index) | FVar(symbol, Type) | Const(id, instantiation)
       | App(Term, Term) | Lam(Type, Term)
```

Use de Bruijn indices (0 = nearest binder). Each node carries or reconstructs a unique type; application requires the argument type match the domain. Free variables use scoped IDs, not name strings alone. Immutable hash-consed DAG nodes may be shared; compare full structure after hash matches. Interner lifetime and theory ownership must be explicit.

## Operations

- shift(d,c,t): increase indices at or above cutoff c by delta d; entering Lam increments c. Negative shifts must reject underflow.
- subst(j,s,t): replace the selected index with s; crossing binders shifts s. Use a single documented substitution convention.
- beta((λA.body) arg): shift(-1,0,subst(0,shift(+1,0,arg),body)) under the standard index-shifting convention.
- free symbols: collect FVar identities and referenced constants, not display strings.
- alpha-equivalence: canonical indices erase binder names; free variable IDs remain significant.
- conversion: normalize only permitted redexes with pinned transparency policy and budget; resource exhaustion is unknown/rejected, never equality.
- type instantiation: capture-free, validates all type variables and constructor arities; apply to assumptions as well as conclusion.

Example:
```text
λx:A. λy:B. x  => Lam(A, Lam(B, BVar(1)))
λx:A. λy:A. y  => Lam(A, Lam(A, BVar(0)))
(λx:A. x) z    => App(Lam(A,BVar(0)), FVar(z,A)) => z
```

## Unification
MIR metavariables carry scope, type and permissible dependencies. Implement first-order syntactic unification with occurs check first. Higher-order pattern unification may solve restricted Miller-pattern problems. General higher-order unification is not a complete terminating algorithm; suspend unsupported constraints and report unsolved goals. Recheck all substitutions in the kernel.

## Exercise
Build a generated suite of well-scoped terms and compare named capture-avoiding substitution with de Bruijn substitution. Test free-variable capture, nested binders and repeated shadowing. Verify typing before and after beta reduction, with ill-typed substitutions rejected. Add bounds for term depth, node count, binder index and reduction fuel.
