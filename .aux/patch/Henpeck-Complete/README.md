# Henpeck completion patch series

Target: Chubek/libstone master at
`981609b0d6b9074120ff8593ccc4d7be2fe6fa73`
("Implemented: the second regiment of Henpeck").

The twelve Git format-patch files are ordered and cumulative. Apply them
from the repository root to that base, or a branch containing that base
with compatible changes:

    unzip Henpeck-Completion-Patches.zip -d henpeck-completion
    cd /path/to/libstone
    git am --whitespace=error ../henpeck-completion/*.patch

Verify exact result when starting from BASE_COMMIT:

    git rev-parse HEAD^{tree}
    cat ../henpeck-completion/RESULT_TREE

| Patch | Implementation |
|---|---|
| 0001 | Finite CTL-to-HOL circuit proof and canonical HPCTL1/HPSAFE1 replay |
| 0002 | Standalone SyGuS command frontend, complete bounded search evidence, minimum-height / finite-grammar exhaustion, native CLI |
| 0003 | Total correctness of scalar programs, all nested-loop rankings, automatic affine / lexicographic search |
| 0004 | Exhaustive named constructor cases and dependent motives lowered to FHI1 |
| 0005 | ChickenML parametric/mutual datatypes, nominal type identity, structural equality, recursive values and higher-order Basis |
| 0006 | SHA-256 local theory locking, native checker-bound build snapshots and versioned stdio LSP |
| 0007 | Signed affine Int inequalities and two-direction equality certificates, axiom-free DPLL(T) integer-to-EUF exchange |
| 0008 | Explicit multiple-succedent classical LK, invertible/focus phases, checked quantifier side conditions, native source tactic |
| 0009 | Generic proof-carrying dependent normalization and applications, CLI |
| 0010 | Generalized Büchi finite fair CTL with SCC discovery and independent nested-fixpoint replay; HPFCTL1 wire format |
| 0011 | Checked leading-universal matrix clausification and closed-goal resolution |
| 0012 | Consolidated completion matrix, updated manuals, CLI end-to-end regression tests |

Patch 0007 necessarily updates the shared Firestone LibProof arithmetic
checker and linear proof producer. It uses exact complementary Int order
rows and two nonnegative combinations for equality; earlier positive
affine FSP1 certificates keep their meaning. Older LibProof checkers reject
the newly supported certificate shapes. Use the patched library with Henpeck.

These are concrete missing capabilities, not a claim of theorem-prover
completeness. The detailed in-tree `cornerstone/Henpeck/COMPLETION.md`
identifies remaining research and implementation work. In particular,
mechanized soundness/completeness proofs of the implementations, general
recursive-term admission, full Standard ML, unrestricted SMT/SyGuS and
fully verified generated compilers are not represented as finished.
No implicit axioms or unchecked theorem admission were introduced.
The checkout was not pushed.
