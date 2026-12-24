# 09 — Dependent type theory (separate backend)

Do not add this backend until simple-HOL admission and artifact replay are stable. Plan a predicative dependent core and pin the proposition sort rules before implementing inductive families.

```text
t ::= Sort(u) | Var(i) | Const(c,levels)
    | Pi(A,B) | Lam(A,t) | App(f,a) | Let(A,v,t)
    | Inductive(id,args) | Constructor(id,args)
    | Elim(id,motive,branches,value)
```

Judgment Γ ⊢ t : A.
- Sort(u) : Sort(u+1), not Type : Type.
- Pi formation computes a universe according to the chosen rules.
- Lambda introduction checks the body in the extended context.
- Application substitutes the argument into the dependent codomain.
- Conversion checks definitional equality with well-typed terms.
- Let substitution, beta, transparent delta and inductive iota reduction are explicit.
- Decide whether eta and proof irrelevance are definitional or only propositional.
- Prop, cumulativity and elimination restrictions are deliberate design choices, not unconditional defaults.

## Induction and recursion
Check inductive constructors for strict positivity, universe constraints, valid parameters and indices before introducing eliminators. Construct motives and branches with type checks. Reject arbitrary general recursion from the proof-level normalizer; use structural descent or checked well-founded recursion. Coinduction needs a separately specified guardedness/productivity condition; keep it out of initial DTT.

## Conversion
Consider normalization by evaluation outside/inside kernel only with an auditable algorithm. Reducibility policy is part of the theory. When normalization exceeds resources, do not claim equality. Metavariables belong to elaboration only.

## Extraction
Erasure of proofs and noncomputational data requires an explicit extraction theorem relative to a target semantics. An extracted program is not automatically equivalent to unsafe C code, native ABI, or side-effecting calls.

### Lab
Type check the polymorphic identity using Pi, then a dependent pair in a later milestone. Reject Type : Type, cyclic universe constraints, negative inductives, ill-scoped dependent substitution and unguarded recursion.
