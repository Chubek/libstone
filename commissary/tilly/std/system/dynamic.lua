return {forms={HasSymbol=true}, options={HasSymbol={library="string"}},
  lower=function(f)
    assert(f.a.library and f.raw~="","HasSymbol requires a library binding and symbol")
    return function(env)
      return tilly_dlsym(assert(env[f.a.library],"unknown library "..f.a.library),f.raw)
    end
  end}
