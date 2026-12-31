# Relational AST rewrites

ASDL's Datalog rewrite provider evaluates real typed, function-free relations
through `novostone::datalog::Program` and its semi-naive evaluator. The provider
uses sfsexp to parse the same strict ASCII S-expression notation as the other
native ASDL providers; it does not embed the independent Novostone textual parser.
No executable statements, file loading, or interpreter scripts are involved.

## Program format

```lisp
(datalog
    (input protected symbol)
    (fact (protected SpecialAdd))
    (decl reducible integer)
    (rule (reducible ?n)
        (ast ?n expr ?tag integer)
        (not (protected ?tag)))
    (rule (replace ?a ?left)
        (ast ?a expr Add integer)
        (reducible ?a)
        (field ?a left ?left)
        (field ?a right ?right)
        (ast ?right expr Number integer)
        (field ?right value ?v)
        (integer ?v 0)))
```

The example names explicit trusted language rules: `Add(left, Number(0))`
is replaced by its existing left subtree. Whether this identity is sound for
the language's evaluation rules is the rule author's responsibility. Relational
typing and AST validation alone do not prove semantic equivalence.

* `(decl relation integer|symbol ...)` declares a derived relation.
* `(input relation integer|symbol ...)` declares an additional base relation.
* `(fact (relation constant ...))` adds a fact to an explicitly declared
  input relation. The reserved AST input relations cannot be modified.
* `(rule (relation TERM ...) BODY ...)` adds a rule. Body literals
  are positive atoms, `(not (relation TERM ...))` for stratified negation,
  `(@smt FORMULA TERM ...)` or `(@exists FORMULA LOWER UPPER TERM ...)`.
  The latter two use Novostone's bounded SMT-LIB2 linear integer guard
  mechanism, with positional variables x0, x1, ... (and w for @exists).
  They test already-bound integer variables; they cannot introduce new values.
* Terms are `?name` variables, `_` wildcards, signed decimal 64-bit integers,
  and all other atoms as symbols. Use `(symbol 123)` for a numeric-looking
  symbol, `(symbol ?x)` for a variable-looking symbol, `(symbol _)` for a
  wildcard-looking symbol, or `(integer -123)` for an explicit integer.
  Spaces and binary symbol bytes must be encoded using the AST wire format.

The engine validates declarations, rule arity, integer/symbol types, variable
bindings and stratification. The reserved derived relation `replace(integer,
integer)` is the output. An empty program performs no rewrite.

## Snapshot relations

Every occurrence of an S-expression term, including list heads and scalar atoms,
has a stable integer identifier for this invocation. IDs are zero-based preorder;
the root is always ID 0. Child indices are zero-based. The input snapshot and
its identifiers are not changed during evaluation.

| Relation | Columns | Meaning |
| --- | --- | --- |
| `root` | id | root term |
| `node` | id, kind | every term; kind is `list` or `atom` |
| `atom` | id, value | atom spelling, as a symbol |
| `child` | parent, index, child | immediate S-expression containment |
| `head` | list, value | first child atom spelling, if any |
| `size` | id, arity | number of children (0 for atoms) |
| `ast` | id, type, tag, semantic | canonical typed node record |
| `field` | owner, name, value | canonical field value term ID |
| `integer` | id, value | canonical `(int DECIMAL)` record, parsed as signed 64-bit |
| `replace` | old, new | proposed term substitution |

`ast`, `field` and `integer` project the canonical typed-AST encoding:
`(node TYPE TAG SEMTYPE (field NAME VALUE) ...)` and `(int DECIMAL)`.
Earlier/lower-level APIs may also use generic S-expressions, for which the
ordinary term facts are still available.

For example, the following performs recursive reachability useful in complex
pattern conditions:

```lisp
(datalog
    (decl descendant integer integer)
    (rule (descendant ?p ?c) (child ?p _ ?c))
    (rule (descendant ?p ?c)
        (child ?p _ ?intermediate)
        (descendant ?intermediate ?c))
    (rule (replace ?r ?t)
        (root ?r)
        (descendant ?r ?t)
        (head ?t target)))
```

For direct generic input `(wrap (mid (target a)))`, the result is `(target a)`.
If multiple targets are found, the provider rejects the ambiguous proposals
instead of silently choosing a replacement.

## Application and budgets

Datalog is evaluated once per provider invocation, on the immutable original
snapshot, to a least fixed point. Each `replace(old,new)` row names an existing
snapshot term. No new term ID or arbitrary constructor tree can be synthesized
by Datalog alone. Other ASDL providers support construction. No insertion or
deletion is implied except by substitution of existing terms.

All proposals are resolved together. For a replaced node, the referenced
snapshot subtree is substituted and nested proposals on that subtree are also
applied. Identity replacements are no-ops; conflicting destinations, invalid
identifiers and cycles in the resulting reference graph are errors, even when
unreachable after another proposal. Application is deterministic and
transactional: the source term is never mutated. ASDL's typed rewriter rechecks
the proposed AST before publishing it.

The common limits bound source parsing, input/output term size and depth.
The provider additionally caps Datalog source to 1 MiB, declarations and
rules to 10,000 statements (or fewer with a lower step limit), facts to eight
times the node budget, work and output traversal to the configured step budget,
and fixed-point rounds to the configured round budget. A byte cap bounds
expanded output. The fixed-point round count is checked before application;
the Datalog work limit independently bounds the evaluation itself. Budget
exhaustion rejects the result, not a partially applied rewrite.

Recursive relational queries, typed joins, stratified negation, SMT guards and
subtree-reference rewrites are supported. Constructing brand-new trees from
relations, unrestricted negation, proof of semantic equivalence and treating a
program as an arbitrary native Novostone source file are outside this adapter's
contract.
