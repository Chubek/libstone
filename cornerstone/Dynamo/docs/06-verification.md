# 6. Verification and IR program synthesis

SMT-based superoptimization connects Dynamo's synthesis, proof, analysis and
rewrite facets. The diagram below describes the broader design, not a claim
that every combination is implemented. For the bounded SSA implementation see
[SSA synthesis](ssa-synthesis.md); for project-level execution and replay see
[strict schedules](21-strict-project-schedules.md).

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

The canonical C++ proof engine emits variable names as SMT simple symbols with
a `v_` prefix. ASCII letters and digits are preserved; every other UTF-8 byte
is escaped as an underscore followed by two uppercase hex digits. In particular,
a literal underscore is `_5F`: `x_2D` becomes `v_x_5F2D`, distinct from
`x-`, which becomes `v_x_2D`. Assumptions supplied as raw SMT Boolean terms
are inserted as written, so callers referring to generated symbols must use
this encoding. Older assumptions using unescaped literal underscores must be
updated; otherwise they can refer to an undeclared or different symbol.
This convention concerns generated canonical proof-engine symbols, not
hand-authored complete SMT scripts.

### Extended synthesis trust boundary

`a07::synthesize_ext` can adopt a non-reflexive candidate only if its
caller-supplied verifier returns `Proved` or `Certified`; an absent verifier
allows only the reflexive fast path. The verifier is a trusted external proof
authority. `verify_synthesis_ext_certificate` checks the outcome, verdict,
endpoint hashes and certificate metadata, but does **not** independently
re-prove non-reflexive equivalence. Consumers requiring independent
authorization should use a replay path appropriate to the obligation, such as
the strict schedule's executor-side replay; a synthesis certificate check by
itself is not that replay.

### 6.2.1 Replay schemes, their budgets, and refusal classes

`a10::strict::auth::replay` (`host/include/dynamo/pipeline.hpp`) is the only
authorization authority for a term-equivalence certificate. It has three
schemes. The producer picks one, and `ReplayCertificate::scheme` is the
additive forcing hook used by `host/tests/replay_crosscheck_test.cpp`;
`Scheme::Auto` reproduces the dispatcher below byte for byte.

The decision rule, in full (`auth::select_scheme`):

1. If `width * |variables| <= kMaxDomainBits` (**20**), the domain is small
   enough to enumerate, so `exhaustive-bitvector` is chosen. This holds
   whatever the term shape is.
2. Otherwise, if both terms are modular-affine (`accumulate_affine`: sums,
   differences and products by a constant), `modular-affine-v1` is chosen.
3. Otherwise `modular-polynomial-v1` is chosen. A term that is neither
   (bitwise, shift, division, a comparison, a zero factor over an unsupported
   subterm) is still *labelled* polynomial and then **refused** by the
   expander. It is never verified by guessing.

| Scheme | Wire name | Decides | Budget |
| --- | --- | --- | --- |
| exhaustive | `exhaustive-bitvector` | any width-uniform term, by evaluation | `width * vars <= kMaxDomainBits` = 20, i.e. at most 2^20 assignments |
| affine | `modular-affine-v1` | terms linear in each variable over Z/2^w | none (one pass over the term) |
| polynomial | `modular-polynomial-v1` | degree ≤ 16 in at most 4 variables | `kMaxPolynomialWork` = 65536 steps, `kMaxPolynomialTerms` = 512 monomials per side, `kMaxPolynomialDegree` = 16, `kMaxPolynomialDepth` = 128 |
| domain | — | at most `kMaxDomainVars` = 4 distinct variables, width in [1, 64] | — |

`ReplayStatus` has four values. The mapping to the verdict vocabulary is:

| `ReplayStatus` | `ReplayResult::code` | Meaning |
| --- | --- | --- |
| `Verified` | `proved` | the obligation was discharged; the only value that authorizes |
| `Rejected` | `counterexample` | concrete refutation (includes the witness assignment) |
| `Rejected` | `malformed`, `mismatch`, `effectful`, `trapped`, `undefined` | the document, binding, effect or definedness is not admissible |
| `Unsupported` | `unsupported`, `unsupported_scheme` | outside the replayable fragment, or symbolic mismatch without a counterexample; no verdict |
| `Unknown` | `budget_exhausted` | a symbolic budget ran out; decides nothing |
| `Unknown` | `domain_too_large` | the declared domain exceeds the bound and the term is not the one symbolic identity exhaustive replay knows |

Nothing except `Verified` authorizes a stage, and `Unknown` is never promoted
to `Verified`. An exhausted budget or an over-large domain is a *resource*
limitation, not a refutation: reporting it as `Rejected` invited reading it as
"disproved", which is why the additive `Unknown` enumerator exists.

Different coefficient maps trigger concrete replay. Small domains are
enumerated completely; wider domains get at most 256 probes using `0`, `1`,
`2` and the maximum value per variable. Probes can refute an identity, but
agreement on those probes leaves it undecided. For example, at width 32 the
polynomial `2^31 * x * (x - 1)` has nonzero coefficients and denotes zero
on every input.

### Quantified rewrite-chain rule checks

`sem::cert::replay` checks versioned registry rules in
`dynamo.certificate/v2` rewrite chains. It binds the exact expected
obligation (including declarations and assumptions), checks every endpoint
variable occurrence against its declaration, and re-matches each rule
against the current term. It recomputes the substitution and result, checks
width and operator premises, and verifies actual purity and totality for
rules that drop or reorder evaluations.

For a rule whose value domain exceeds the enumeration budget, the checker
replaces each distinct term metavariable with its own fresh bit-vector
variable at the matched width. Equal modular polynomial coefficients prove
the registry rule for **all** assignments of these metavariables at this
width and operator, including equal uses of repeated metavariables. The
checker requires pure-total substitutions for this wide path. Proving one
instantiated polynomial pair in strict pipeline replay does not establish
any reusable rule. A coefficient mismatch alone is inconclusive; a
refutation requires a concrete, re-executed witness. Term-level polynomial
limits also apply to rule checks, and `ReplayOptions::max_polynomial_work`
can reduce the budget shared across the whole rewrite chain. Without a
checked proof, fallback to an engine-generated SMT query requires an explicit
trust option and returns a result labeled `trusted-smt`, with
`machine_checked == false`.

### The cross-check corpus

`host/tests/replay_crosscheck_test.cpp` forces each scheme on identical terms
and asserts that every scheme which *can* decide agrees with exhaustive
enumeration and with the other schemes:

- widths 1..8 over two variables, all three schemes, for a symmetric identity,
  a cancellation and a false pair, with the enumerated assignment count checked;
- modular overflow at widths 4, 8 and 64, including a coefficient that is 0
  mod 2^w but not as an integer (256·x ≡ 0 mod 2^8) and its near miss
  (256·x ≢ x);
- cancellation `(x - y) + y`, `(x + y) - y`, `(x + c) - c` at widths 4..64;
- all permutations of 2, 3 and 4 variables for a symmetric identity (all 24 at
  width 8 through the symbolic schemes, six of them also enumerated at a 16-bit
  domain), and a non-symmetric pair that must fail (and does fail) for every
  permutation;
- zero factors over an effectful term, over an unsupported subterm, and over an
  undeclared variable — all three refuse, so a zero coefficient never licenses
  dropping a subterm or an effect;
- malformed certificates: truncated, witness-free (self-hash only), wrong
  domain, wrong witness width, wrong variable set, tampered payload, tampered
  evidence, a witness for a different source term, an unknown scheme and a
  non-proof-grade verdict;
- both sides of every budget boundary: 20/21 domain bits, 4/5 variables,
  degree 16/17, expansion depth 128/129, 512/513 monomials, and exactly
  65,536/65,537 work units;
- a refused stage publishes no target artifact and the same refusal replayed
  twice is byte-identical.

This is cross-checked *evidence* over a fixed corpus, plus exhaustive
enumeration over the small domains. It is not a proof that the schemes agree on
all terms, and the 64-bit affine/polynomial paths are machine-checked
deterministically but not enumerated.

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
