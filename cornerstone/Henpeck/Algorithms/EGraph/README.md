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
supplied), RoundLimit, NodeLimit, MatchLimit or ResourceLimit along with
counters. MatchLimit covers both the number of matches processed and the
size of intermediate e-matching state lists. A bound is not saturation or
disequality. After a general resource exhaustion discard the mutable graph.

`extract(id, cost)` relaxes positive additive local costs over canonical
nodes, including cyclic classes. Custom costs must be deterministic,
strictly positive, and local to the node operator/type/rigid leaf rather
than descendant syntax. They are evaluated once per canonical node per
extraction. Candidates whose totals do not fit in `uint64_t` are skipped;
if no representable result exists for the requested class, extraction raises
ResourceLimit.

Extraction does not insert the result or its subterms, so it can recombine
children even when the graph is at its node cap. For example, with
`f(f(a)) = b` in context, extracting from `g(f(f(a)))` can return `g(b)`
without interning that application. The closure resolves its child
witnesses, replays a congruence proof for the new application, and composes
it with its existing equality paths. `extract`, `explain(a,b)` and the
bounded `tactic()` adapter return independently checked FSP1 certificates.
The search index and cost callback are outside the trusted checker.

This is not a full higher-order e-graph (binders are opaque), e-class
analysis framework, symbolic conditional rewrite engine, or complete
equational prover; it has bounded e-matching and stores concrete witnesses
as well as canonical signatures. It makes no claim that an optimum over
the finite saturated index is globally optimal over absent expressions.
