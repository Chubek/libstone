# ASDL equality saturation provider

The C++20 function `asdl::rewrite::egraph(root, rules, limits)` in
`<asdl/rewrite.hpp>` uses the vendored EquinoxNG `EGraph` directly. It interns
nodes, uses `EClassId` substitutions for e-matching (including repeated
variables), merges equivalent instances, rebuilds congruence and extracts a
finite lowest-AST-size representative with EquinoxNG's bounded extractor.

For example, the following ordered rule bank reduces `(Add x 0)` to `x`:

```text
(Add ?x ?y) => (Add ?y ?x)
(Add 0 ?x)  => ?x
```

Rules are directional searches followed by equality merges. The graph retains
the original and alternative forms, so an enabling transformation need not
reduce syntax size. A variable is any nonempty name prefixed by `?`; the
replacement may refer only to bound variables. Concrete input atoms are not
variables. Lists must be empty or have a fixed atom in their head position;
list-head variables and nested-list heads are not supported. Atoms and
nullary lists are distinct, and concrete string payloads are interpreted as
opaque bytes, not numbers.

Match discovery uses a snapshot of the class set before applying each rule.
New matches from later rules are discovered during subsequent rounds; the
provider stops when a round adds no nodes or merges. Extraction minimizes the
count of term nodes, including list heads. Equal-cost ties use deterministic
EquinoxNG insertion order rather than a lexical ordering. If the round limit
is reached, the result is the best finite representative found under those
rounds; it is not a claim of full saturation or global optimality over all
instantiations of the rules.

`limits.nodes` bounds the input term, the total rule-bank term count (a
separate budget), unique e-nodes, and extracted term size. `limits.depth`
bounds terms before encoding and after extraction, with a maximum of 256 to
bound recursive traversal. `limits.steps` counts work checkpoints in the
matcher, congruence rebuild, extraction, insertion and provider loops; this
is not a wall-clock or memory quota. Exhausting node, depth or work limits
throws and discards the graph. A zero round limit or empty rule bank returns
the input after validating rule/term shapes. All rules are validated before
saturation begins, including unused rules. There is no implicit default
rewrite bank.

This generic term API does not infer a programming language's equality
relation, type system, evaluation order, numerical overflow, capture, or
side effects. E-graph equations must be justified by the caller for the
selected typed/effect context. The ASDL typed AST rewrite layer must check
proposed output against its authoritative structural/semantic model; even
successful type preservation is not a proof of behavioral equivalence. In
particular, arithmetic identities that erase or duplicate a subtree cannot
be enabled for effectful or trapping subtrees merely because their result
types match.
