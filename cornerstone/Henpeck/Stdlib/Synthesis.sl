(set-logic LIA)
(synth-fun sum ((a Int) (b Int)) Int
  ((Expr Int)) ((Expr Int (0 a b (+ Expr Expr)))))
(declare-var x Int)
(declare-var y Int)
(constraint (= (sum x y) (+ x y)))
(check-synth)
