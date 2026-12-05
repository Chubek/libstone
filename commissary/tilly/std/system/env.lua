return {forms={Get=true}, options={Get={default="string"}},
  lower=function(f)
    assert(f.raw~="","Get requires an environment variable name")
    return function() return tilly_getenv(f.raw) or f.a.default or "" end
  end}
