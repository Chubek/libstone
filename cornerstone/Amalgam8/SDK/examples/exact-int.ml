(* MiniML exact-int profile; this is not machine-width OCaml arithmetic. *)
type number = int
let quotient : number = (-7) / 3
let remainder = (-7) mod 3
let large = 9007199254740993 + 2
let ok = quotient = -2 && remainder = -1
