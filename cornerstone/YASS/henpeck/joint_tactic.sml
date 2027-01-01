(* Prove separate constraints separately. In particular this gives the
   bitvector tactic a smaller obligation than the full joint specification. *)
fun splitConstraints 0 finish = finish
  | splitConstraints depth finish =
    Henpeck.first
        (Henpeck.complete
            (Henpeck.thenAll (Henpeck.split, splitConstraints (depth - 1) finish)),
         finish)

fun main goal =
    let
        val decide = Henpeck.first (Henpeck.refl,
            Henpeck.first (Henpeck.bvDecide, Henpeck.auto))
        val finish =
            if Henpeck.assumptionCount goal = 0 then decide
            else Henpeck.first (Henpeck.assumption, decide)
    in
        if Henpeck.goalKind goal = "and" then splitConstraints 8 finish
        else finish
    end
