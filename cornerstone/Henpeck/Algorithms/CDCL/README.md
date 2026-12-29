# CDCL SAT and bit-blasting

This layer supersedes decision-trail negation learning for new callers while preserving
LibProof's existing trusted replay rules. It provides deterministic watched-literal
Boolean constraint propagation, a decision-level trail, antecedent (reason) clauses,
first-UIP reverse-resolution analysis, an asserting clause, nonchronological backjump,
conflict activity branching and phase saving. It is an addition-only CDCL engine.

`cdcl::solve(CNF, variable_count, Limits)` distinguishes Satisfiable, Unsatisfiable,
ResourceLimit and Invalid. SAT results provide a total indexed Boolean assignment,
checked against every original clause. UNSAT results carry a RUP addition sequence
ending in the empty clause, independently verified against the original CNF, not the
solver's mutable trail. Search and independent SAT replay share a step budget.
Clause and literal storage, decision depth, and dimensions are bounded. Malformed
input (including invalid literals in clauses after an empty clause) never produces
a proof.

`cdcl::prove(theory, judgment, bitvectors, policy, limits)` uses LibProof's actual
deterministic propositional or bit-vector circuit encoder. It returns an ordinary
RUP/BitBlastRUP certificate only after exact original-judgment kernel replay.
The propositional abstraction treats other well-typed Boolean terms as opaque;
bit-blasting supports Bool and fixed-width BV equality, Boolean connectives, modular
add/sub/neg/mul, bitwise operations, unsigned comparisons and logical shifts with
out-of-range zeroing. The encoder deliberately relaxes unspecified BV/Bool terms
as opaque bits; a SAT result of that relaxation is not an HOL model. These proof
producers require the classical foundation and explicit classical policy.

`cdcl::tactic(false)` and `cdcl::tactic(true)` are portable LibProof tactics.
Independent clients can call `verify_model` or `verify_refutation`; they fail closed
on malformed input or resource exhaustion.

No claims of industrial-scale performance: there are no restart schedules, learned
clause deletion, incremental assumption literals, LRAT hints or DRAT deletion.
The implementation is exact for finite CNF when budgets permit; proof generation
and verification can exhaust resources. Tests compare thousands of small CNFs to
exhaustive truth tables, exercise watch moves/nonchronological jumps and use an
independent reflective oracle for small bit-vector laws.
