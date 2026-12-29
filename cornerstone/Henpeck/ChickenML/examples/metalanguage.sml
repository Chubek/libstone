fun sum [] = 0
  | sum (x :: xs) = x + sum xs
fun map f [] = []
  | map f (x :: xs) = f x :: map f xs
val identity = fn x => x
val main = (sum (map (fn x => x * 2) [1,2,3]), identity true, identity "Henpeck")
