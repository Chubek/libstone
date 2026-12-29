# Proof-bearing equality saturation

The e-graph stores concrete term witnesses in its union-find engine and
hash-conses canonical typed e-node signatures (operator/rigid leaf and
canonical child classes). Rebuild validates congruence and constructs exact
proof edges. Insertion never relies on equivalence of class IDs alone.

`Equation::admit` accepts a kernel-checked equality, optionally headed by
universal quantifiers; `assumption` accepts an exact equation in context.
Quantified parameters are typed; all other free symbols rigid. Rules are
binder-free. Every direction must obtain values for every parameter by
e-matching its source. `EGraph::add(equation, Directions::Forward|Reverse|Both)`
lets the caller constrain potentially expansive directions. The default is
both directions. Repeated variables match by e-class identity, not merely
syntactic equality. For each match, representative terms instantiate the
rule; rebuilding must verify the instantiated source lies in the matched
class, and independently replayed certificates authorize unions.

`saturate()` reports Saturated, GoalReached (when an optional goal pair is
supplied), RoundLimit, NodeLimit, MatchLimit or ResourceLimit along with counters; a bound is not saturation or disequality.
After a resource exhaustion discard the mutable graph. `extract(id, cost)`
relaxes positive additive local costs over canonical nodes, including cyclic
classes, and constructs a cheapest finite expression. Custom costs must be
deterministic, strictly positive, and local to the node operator/type/rigid
leaf rather than descendant syntax. The extracted expression may combine
children in a concrete term never previously inserted. The closure must
construct an independent HOL equality certificate from the original node
to the extracted term. `explain(a,b)` and the bounded `tactic()` adapter
return the same checked FSP1 evidence.

This is not a full higher-order e-graph (binders are opaque), e-class
analysis framework, symbolic conditional rewrite engine, or complete
equational prover; it has bounded e-matching and stores concrete witnesses
as well as canonical signatures. It makes no claim that an optimum over
the finite saturated index is globally optimal over absent expressions.
