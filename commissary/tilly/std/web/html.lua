local escaped={["&"]="&amp;",["<"]="&lt;",[">"]="&gt;",['"']="&quot;",["'"]="&#39;"}
return {forms={Escape=true}, options={Escape={from="string"}}, lower=function(f)
  return function(env)
    local text=f.a.from and assert(env[f.a.from],"unknown HTML value "..f.a.from) or f.raw
    return (text:gsub("[&<>\"']",escaped))
  end
end}
