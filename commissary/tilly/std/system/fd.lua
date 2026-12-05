return {forms={Open=true,Read=true,Write=true,Close=true},
  options={Read={fd="expression",count="number"},Write={fd="expression"},Close={fd="expression"}},
  lower=function(f)
    f.a.name=f.op:lower()
    return f.system_core.lower({op="SystemCall",a=f.a,raw=f.raw})
  end}
