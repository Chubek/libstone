open Stlc
let atom name = T(name,[])
let int_lit = T("Integer",[atom "7"])
let id = T("Lambda",[atom "x";atom "TInt";T("Var",[atom "x"])])
let () =
  assert (infer (atom "Empty") (T("Apply",[id;int_lit])) = atom "TInt");
  try
    ignore (infer (atom "Empty") (T("Plus",[int_lit;T("Boolean",[atom "True"])])));
    failwith "accepted an ill-typed term"
  with Failure_rule -> ()
