# 6. Verification and IR program synthesis

SMT-based superoptimization is the central interaction between Dynamo's
synthesis, proof, analysis and rewrite facets. This chapter describes the
contract between them. It is a specification: no Dynamo driver performs this
loop yet.

## 6.1 The superoptimization loop

Superoptimization synthesises a program that is semantically equivalent to an
existing program while minimising an objective: instruction count, latency,
code size, register pressure or energy consumption. Unlike conventional
optimization, which applies predefined transformations, superoptimization
searches a space of possible programs and uses a solver to establish
correctness.

```
source IR fragment
      |
      +--> analysis facet: facts, types, effects, definedness
      |
      +--> synthesis facet: bounded grammar + objective
      |         |
      |         v
      |    candidate program  <--- counterexample (CEGIS)
      |
      +--> proof facet: equivalence / refinement obligation
      |         |
      |         v
      |    proved | disproved | unknown | trusted assumption
      |
      +--> cost profile (opt-in measurement) ---> extraction
```

SMT-LIB2 is the language in which the semantics, constraints and proof
obligations of the search are expressed. The solver is the reasoning engine;
the superoptimizer orchestrates the search. `headstone/SMTLIB2` supplies the
script surface and the bounded solving facilities; `firestone/libisel` supplies
selection plans; `sandstone/archml` and `cornerstone/Archon` supply instruction
semantics and cost data.

## 6.2 Obligations

An obligation is a contract with `dynamo.obligation.v1` shape
(see `examples/02-graphical-ssa/contracts/obligation.schema.json`). Its input
carries:

| Field | Meaning |
| --- | --- |
| `protocol` | Always `dynamo.obligation.v1` |
| `kind` | `equivalence`, `refinement`, `rewrite-correctness`, `translation-validation`, `safety`, `invariant` |
| `source`, `candidate` | The two representations being compared |
| `assumptions` | Preconditions, feature predicates and definedness conditions |
| `smt` | The SMT-LIB2 script, or a reference to one |
| `logic` | The SMT-LIB2 logic the script is checked under (defaults to `Bool`) |
| `expect` | The `check-sat` result that discharges the goal: `unsat` (the negated-goal convention, default) or `sat` |
| `bounds` | The bounded-solving budget: `max_variables`, `max_work` |

The discharge result — `verdict` (`proved`, `disproved`, `unknown`,
`trusted assumption`) and checker information — comes from the Pebble, not
from an input field. `dynamo verify --contract PATH [--name NAME] [PROJECT_DIR]`
checks one validated JSON obligation and exits successfully only for `proved`.
That mode does not derive an obligation from an IR program, run a facet
pipeline, or establish that the supplied formula faithfully models a
transformation. For a fixed, acyclic integer SSA subset,
[`verify --program ... --against ...`](08-ssa-programs.md#checking-a-rewrite-candidate)
instead generates the obligation from two structurally verified programs.

A timeout, an exhausted budget or an unavailable solver yields `unknown`. An
`unknown` is never promoted to `proved`, and a `trusted assumption` is reported
as such: it is a declared input to a proof, not a discharged obligation. This
is the same discipline as `novostone/PCC`, which explicitly does not claim an
artifact is proved merely because code was emitted.

## 6.3 Proof-carrying output

`novostone/PCC` builds deterministic optimization artifacts from verified IR,
records the accepted rewrite prefix, emits local SMT-LIB2 proof obligations and
models register allocation. Dynamo's proof facet uses it as the certificate
format for rewrites and translations:

- accepted rewrites carry the obligation that discharged them;
- a generated IR may carry a certificate bundle that an independent checker can
  replay;
- a certificate whose obligations are `unknown` is labelled accordingly and
  cannot be used as evidence of correctness.

`wetstone/verification` and `third_party/satie` are the other checkers a
binding may name. The adapter records which one was used; the verdict belongs
to the obligation, not to the adapter.

## 6.4 Synthesis bounds and objectives

Every synthesis request declares:

- the grammar of admissible programs (instruction set, expression depth,
  sequence length, number of virtual registers);
- the search algorithm (exhaustive enumeration, CEGIS, equality saturation,
  constraint-based synthesis);
- the objective and its cost dimensions;
- the bounds that make the search finite.

A candidate is checked before adoption. A candidate produced by an LLM through
`third_party/openaipp`, or by an external plugin, is `external` provenance and
must pass the same obligation discharge as a solver-generated candidate.

## 6.5 Definedness and effects

Equational reasoning is restricted to pure, total expressions. Effectful
operations, traps, nondeterminism and compiler-specific undefined behaviour
need effect tokens, regions or directed refinement rules. Architectural
undefined behaviour and compiler-IR poison remain distinct concepts; a
translation validation obligation must state which model it uses.

Concretely, an equivalence check must preserve:

- observable effects and their order;
- exception and trap behaviour;
- definedness conditions;
- memory and concurrency model assumptions.

## 6.6 Relation to the other facets

The analysis facet supplies the facts that make an obligation decidable
(ranges, known bits, aliasing, effects). The rewrite facet supplies the
transformation whose correctness is being established. The synthesis facet
supplies the candidate. The proof facet is the gate. Keeping all four in one
database is what lets a verified candidate become a rewrite rule, a selection
pattern or a contract in a later project without re-deriving its justification.
