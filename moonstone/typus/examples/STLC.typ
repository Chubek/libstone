module STLC
variant Ty { TInt TBool Arrow(Ty,Ty) }
variant Expr {
    Var(String)
    Integer(Int)
    Boolean(Bool)
    Lambda(String,Ty,Expr)
    Apply(Expr,Expr)
    Plus(Expr,Expr)
}
variant Context { Empty extend(Context,String,Ty) }
variant MaybeTy { None Some(Ty) }
signature lookup : Context -> String -> MaybeTy
judgment HasType(ctx : Context, expr : Expr, ty : Ty) : Prop
notation HasType(G,e,T) = `G |- e : T`
rule T-Integer {
    given G : Context n : Int
    conclude G |- Integer(n) : TInt
}
rule T-Bool {
    given G : Context b : Bool
    conclude G |- Boolean(b) : TBool
}
rule T-Var {
    given G : Context x : String A : Ty
    require lookup(G,x) = Some(A)
    conclude G |- Var(x) : A
}
rule T-Plus {
    given G : Context x,y : Expr
    premise G |- x : TInt
            G |- y : TInt
    conclude G |- Plus(x,y) : TInt
}
rule T-Abs {
    given G : Context x : String e : Expr A,B : Ty
    premise extend(G,x,A) |- e : B
    conclude G |- Lambda(x,A,e) : Arrow(A,B)
}
rule T-App {
    given G : Context f,x : Expr A,B : Ty
    premise G |- f : Arrow(A,B)
            G |- x : A
    conclude G |- Apply(f,x) : B
}
