(* A ChickenML extension is an ordinary pure SML program over Henpeck values. *)
fun intros 0 tactic = tactic
  | intros n tactic = Henpeck.thenAll (Henpeck.intro, intros (n - 1) tactic)

val solve = Henpeck.first (Henpeck.assumption, Henpeck.auto)
val split = Henpeck.thenAll (Henpeck.split, solve)
val onLeft = Henpeck.thenAll (Henpeck.left, Henpeck.assumption)
val onRight = Henpeck.thenAll (Henpeck.right, Henpeck.assumption)
val cases = Henpeck.cases (Henpeck.first (onRight, onLeft), Henpeck.first (onLeft, onRight))

fun main goal =
  if Henpeck.goalKind goal = "imp"
  then intros 1 (Henpeck.first (split, solve))
  else if Henpeck.goalKind goal = "or"
  then Henpeck.first (cases, solve)
  else Henpeck.first (split, solve)
