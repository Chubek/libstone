(dynamo-profile
  (name skein)
  (operation braid
    (representation graph)
    (operands (a int:8) (b int:8))
    (results (r int:8))
    (traits Pure)
    (effects Pure)
    (semantics (Add 8 (Mul 8 (Var 8 "a") (Var 8 "b")) (Const 8 0))))
  (operation strand
    (representation graph)
    (operands (a int:8))
    (results (r bool))
    (traits Pure)
    (effects Pure)
    (semantics (SLT 1 (Var 8 "a") (Const 8 0)))))
