module Eval
variant Term { Lit(Int) Sum(Term,Term) }
judgment Eval(e : Term, result : Int) : Prop
rule Literal {
    given n : Int
    conclude Eval(Lit(n),n)
}
rule Addition {
    given a,b : Term x,y,z : Int
    premise Eval(a,x)
            Eval(b,y)
    require x + y = z
    conclude Eval(Sum(a,b),z)
}
