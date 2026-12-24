module SequentIR
variant Ty { U32 BoolT Linear(Ty) Affine(Ty) }
judgment Compatible(A : Ty, B : Ty) : Prop
rule Identity {
    given A : Ty
    conclude Compatible(A,A)
}
judgment Primitive(Op : String, A : Ty, B : Ty, R : Ty) : Prop
rule Add { conclude Primitive("add",U32,U32,U32) }
rule Sub { conclude Primitive("sub",U32,U32,U32) }
rule Mul { conclude Primitive("mul",U32,U32,U32) }
rule And { conclude Primitive("and",U32,U32,U32) }
rule Or { conclude Primitive("or",U32,U32,U32) }
rule Xor { conclude Primitive("xor",U32,U32,U32) }
rule Shl { conclude Primitive("shl",U32,U32,U32) }
rule Shr { conclude Primitive("shr",U32,U32,U32) }
rule Eq { conclude Primitive("eq",U32,U32,BoolT) }
rule Ne { conclude Primitive("ne",U32,U32,BoolT) }
rule Lt { conclude Primitive("lt",U32,U32,BoolT) }
rule Le { conclude Primitive("le",U32,U32,BoolT) }
rule Gt { conclude Primitive("gt",U32,U32,BoolT) }
rule Ge { conclude Primitive("ge",U32,U32,BoolT) }
judgment Unary(Op : String, A : Ty, R : Ty) : Prop
rule Copy {
    given A : Ty
    conclude Unary("copy",A,A)
}
rule AcquireLinearU32 { conclude Unary("acquire",U32,Linear(U32)) }
rule AcquireLinearBool { conclude Unary("acquire",BoolT,Linear(BoolT)) }
rule AcquireAffineU32 { conclude Unary("acquire",U32,Affine(U32)) }
rule AcquireAffineBool { conclude Unary("acquire",BoolT,Affine(BoolT)) }
rule ReleaseLinear {
    given A : Ty
    conclude Unary("release",Linear(A),A)
}
rule ReleaseAffine {
    given A : Ty
    conclude Unary("release",Affine(A),A)
}
