# A deliberately small C-like object language; no C integer promotions/ABI.
module Clike
variant Ty { CInt CBool Ptr(Ty) }
variant Expr { Integer(Int) Boolean(Bool) Var(String) Add(Expr,Expr)
               Address(Expr) Deref(Expr) }
variant Context { Empty extend(Context,String,Ty) }
variant MaybeTy { None Some(Ty) }
signature lookup : Context -> String -> MaybeTy
judgment HasType(G : Context,e : Expr,T : Ty) : Prop
judgment Lvalue(G : Context,e : Expr,T : Ty) : Prop
notation HasType(G,e,T) = `G |- e : T`
rule IntegerType { given G : Context n : Int conclude G |- Integer(n) : CInt }
rule BooleanType { given G : Context b : Bool conclude G |- Boolean(b) : CBool }
rule VariableType { given G : Context x : String T : Ty
    require lookup(G,x) = Some(T) conclude G |- Var(x) : T }
rule AddType { given G : Context x,y : Expr
    premise G |- x : CInt G |- y : CInt conclude G |- Add(x,y) : CInt }
rule AddressType { given G : Context e : Expr T : Ty
    premise Lvalue(G,e,T) conclude G |- Address(e) : Ptr(T) }
rule DerefType { given G : Context e : Expr T : Ty
    premise G |- e : Ptr(T) conclude G |- Deref(e) : T }
rule VariableLvalue { given G : Context x : String T : Ty
    require lookup(G,x) = Some(T) conclude Lvalue(G,Var(x),T) }
rule DerefLvalue { given G : Context e : Expr T : Ty
    premise G |- e : Ptr(T) conclude Lvalue(G,Deref(e),T) }
