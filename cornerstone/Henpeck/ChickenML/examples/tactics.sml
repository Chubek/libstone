(* A ChickenML extension is an ordinary pure SML program over Henpeck values. *)
fun intros 0 tactic = tactic
  | intros n tactic = Henpeck.thenAll (Henpeck.intro, intros (n - 1) tactic)

val solve = Henpeck.first (Henpeck.assumption, Henpeck.auto)
val split = Henpeck.thenAll (Henpeck.split, solve)

fun main goal =
  if Henpeck.goalKind goal = "imp"
  then intros 1 (Henpeck.first (split, solve))
  else Henpeck.first (split, solve)
