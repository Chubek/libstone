(* Bounded constructive goal search for IHOL and HOL.

   logicLeaf : Henpeck.tactic
     Close by exact assumption or definitional reflexivity.
   logicInvert : int -> Henpeck.tactic
     Before each right-rule step try logicLeaf; otherwise introduce a
     universal, implication or negation, or split a conjunction. Apply at
     most this many steps along a branch, leaving other goals pending.
   logicDirect : int * int -> Henpeck.tactic
     Search without elimination. The pair gives right-rule steps per phase
     and disjunction injections per path. After inversion, try logicLeaf;
     otherwise try left and then right, requiring the chosen branch to close.
     Start a fresh inversion phase after each injection.
   logicConstructive : int * int -> Henpeck.tactic
     Like logicDirect, also try one case analysis per proof path, on the
     first disjunctive hypothesis in native canonical order. Prove each
     case by logicDirect with the remaining injection budget.
   logicSearch : int -> (int -> Henpeck.tactic) -> int -> Henpeck.tactic
     Customize the closing tactic used after inversion. It receives the
     remaining injection budget. Its result must close before it is chosen.

   The bounds are clamped to 0..16 steps and 0..3 injections so the
   library-generated plan stays small. Native replay still limits total work.
   A failed branch restores the original open goal; resource errors abort.
   This is a partial search for constructive derivations, with no
   implication/conjunction elimination, witness synthesis or backtracking
   over which hypothesis to use for cases.

   ChickenML has no module loader. To reuse, concatenate this file with
   your top-level declarations (e.g. val main = logicDirect (6, 1)).
   From cornerstone/Henpeck, with h, parser and hencheck set to the built
   executable paths and proofs a new directory:

     "$h" check --intuitionistic --chicken logic ChickenML/chickenml.py \
         "$parser" Stdlib/ChickenLogic.sml --out "$proofs" Stdlib/ChickenLogic.hen
     "$hencheck" --no-classical "$proofs/case_transport.fst" "$proofs/case_transport.fsp"

   The ML code only emits CHICKENML-PLAN/1 plans. Native replay checks the
   exact theory and judgment; hencheck independently checks the exported
   FST/FSP1 pair under the no-classical, no-declared-axioms policy.
*)

val logicLeaf = Henpeck.first (Henpeck.assumption, Henpeck.refl)

fun logicInvert rounds =
    let
        val step = Henpeck.first (logicLeaf,
            Henpeck.first (Henpeck.introForall,
                Henpeck.first (Henpeck.intro,
                    Henpeck.first (Henpeck.split, Henpeck.noop))))
        val count = if rounds < 0 then 0 else if rounds > 16 then 16 else rounds
    in
        Henpeck.repeat (count, step)
    end

(* A non-closing finish is inapplicable before attempting either injection. *)
fun logicSearch rounds finish choices =
    let
        val invert = logicInvert rounds
        fun search remaining =
            let
                val leaf = Henpeck.complete (finish remaining)
                val decide =
                    if remaining = 0 then leaf
                    else
                        let
                            val branch = search (remaining - 1)
                        in
                            Henpeck.first (leaf, Henpeck.first
                                (Henpeck.thenAll (Henpeck.left, branch),
                                 Henpeck.thenAll (Henpeck.right, branch)))
                        end
            in
                Henpeck.complete (Henpeck.thenAll (invert, decide))
            end
        val count = if choices < 0 then 0 else if choices > 3 then 3 else choices
    in
        search count
    end

fun logicDirect (rounds, choices) =
    logicSearch rounds (fn _ => logicLeaf) choices

fun logicConstructive (rounds, choices) =
    logicSearch rounds
        (fn remaining =>
            let val branch = logicDirect (rounds, remaining)
            in Henpeck.first (logicLeaf, Henpeck.cases (branch, branch))
            end)
        choices

val main = logicConstructive (8, 2)
