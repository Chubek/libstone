(* Presentation only; the registry retains the immutable original theorem. *)
val heading = "ChickenML proof report:\n"

fun main text =
  if String.isPrefix heading text then text
  else String.concat [heading, text]
