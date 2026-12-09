local escaped={['"']='\\"',["\\"]="\\\\"}
return {forms={String=true}, options={String={from="string"}}, lower=function(f)
  return function(env)
    local text=f.a.from and assert(env[f.a.from],"unknown JSON value "..f.a.from) or f.raw
    assert(utf8.len(text),"JSON string requires UTF-8")
    return '"'..text:gsub('[%z\1-\31"\\]',function(c)
      return escaped[c] or string.format("\\u%04x",c:byte())
    end)..'"'
  end
end}
