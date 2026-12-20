# Annotated monomorphic ML-like core, not Hindley-Milner let-polymorphism.
module MLlike
variant Ty { TInt TBool Arrow(Ty,Ty) Product(Ty,Ty) }
variant Expr { Lit(Int) BoolLit(Bool) Var(String) Lam(String,Ty,Expr)
               App(Expr,Expr) Let(String,Expr,Expr) Pair(Expr,Expr)
               If(Expr,Expr,Expr) }
variant Context { Empty extend(Context,String,Ty) }
variant MaybeTy { None Some(Ty) }
signature lookup : Context -> String -> MaybeTy
judgment HasType(G : Context,e : Expr,T : Ty) : Prop
notation HasType(G,e,T) = `G |- e : T`
rule LiteralType { given G : Context n : Int conclude G |- Lit(n) : TInt }
rule BooleanType { given G : Context b : Bool conclude G |- BoolLit(b) : TBool }
rule VariableType { given G : Context x : String T : Ty
    require lookup(G,x) = Some(T) conclude G |- Var(x) : T }
rule LambdaType { given G : Context x : String e : Expr A,B : Ty
    premise extend(G,x,A) |- e : B conclude G |- Lam(x,A,e) : Arrow(A,B) }
rule ApplyType { given G : Context f,x : Expr A,B : Ty
    premise G |- f : Arrow(A,B) G |- x : A conclude G |- App(f,x) : B }
rule LetType { given G : Context x : String v,e : Expr A,B : Ty
    premise G |- v : A extend(G,x,A) |- e : B conclude G |- Let(x,v,e) : B }
rule PairType { given G : Context x,y : Expr A,B : Ty
    premise G |- x : A G |- y : B conclude G |- Pair(x,y) : Product(A,B) }
rule IfType { given G : Context t,x,y : Expr A : Ty
    premise G |- t : TBool G |- x : A G |- y : A conclude G |- If(t,x,y) : A }
