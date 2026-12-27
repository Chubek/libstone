(* A café counter using the Standard ML Basis library. (* Nested comment. *) *)
signature COUNTER =
sig
  type t
  val empty : t
  val add : t * int -> t
  val total : t -> int
end

functor Counter (Seed : sig val initial : int end) :> COUNTER =
struct
  datatype t = Count of int
  val empty = Count Seed.initial
  fun add (Count current, amount : int) = Count (current + amount)
  fun total (Count current) = current
end

structure Sample = Counter (struct val initial = 2 end)

infix 6 <+>
fun counter <+> amount = Sample.add (counter, amount)

val result : string =
  let
    val populated = List.foldl (fn (amount, acc) => acc <+> amount)
                               Sample.empty [1, 2, 3]
  in
    case SOME (Sample.total populated) of
        SOME total => Int.toString total
      | NONE => "empty"
  end
