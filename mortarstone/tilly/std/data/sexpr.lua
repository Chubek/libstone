return {forms={Parse=true, Render=true, Eval=true},
  lower=function(f)
    if f.op=="Eval" then return f.prelude_expr.lower({raw=f.raw,a={notation="polish"}}) end
    local result=tilly_sexpr(f.raw)
    return function() return result end
  end}
