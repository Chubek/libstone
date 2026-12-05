local forms={Call=true,Define=true,Param=true,Returns=true,Let=true,If=true,Condition=true,Then=true,Raise=true,Return=true}
local function lookup(env,path)
  local base,field=path:match("^([%w_]+)%.([%w_]+)$")
  if base then
    local object=assert(env[base],"undefined value "..base)
    assert(object[field]~=nil,"undefined field "..path)
    return object[field]
  end
  assert(env[path]~=nil,"undefined value "..path)
  return env[path]
end
local function plan(def, peg, file, markup)
  assert(not def.a.inherit,"procedure inheritance is outside the first pass")
  local names, steps={},{}
  local parameter
  local parameters={}
  local returned=false
  local resulttype
  local function require_name(name)
    assert(type(name)=="string" and name:match("^[%a_][%w_]*$"),"invalid binding name")
    assert(not names[name],"duplicate binding "..name)
  end
  for _,f in ipairs(def.kids) do
    assert(not returned,"unreachable form "..f.head)
    if f.module==peg and f.op=="Define" then
      require_name(f.a.name)
      names[f.a.name]="grammar"
      local grammar=peg.compile(f)
      steps[#steps+1]=function(env) env[f.a.name]=grammar end
    elseif f.evaluate then
      steps[#steps+1]=function(env) f.evaluate(env) end
    elseif f.module~=def.module then error("invalid procedure form "..f.head)
    elseif f.op=="Param" then
      assert(f.a.type=="String" or f.a.type=="Number" or f.a.type=="Boolean","expected one String parameter")
      require_name(f.a.name)
      parameter=parameter or f.a.name
      parameters[#parameters+1]=f.a.name
      names[f.a.name]=f.a.type:lower()
    elseif f.op=="Returns" then
      local types={String=true,Number=true,Boolean=true}
      assert(not resulttype and (types[f.a.type] or (markup and f.a.type==markup..".Document")),
             "expected String, Number, Boolean, or an imported markup Document return type")
      resulttype=f.a.type
    elseif f.op=="Let" then
      require_name(f.a.name)
      local e=f.kids[1]
      assert(#f.kids==1 and e,"Let requires one expression")
      local rhs
      if e.module==file and e.op=="ReadText" then
        assert(names[e.raw]=="string","ReadText requires a path")
        names[f.a.name]="string"
        rhs=function(env) return file.read(env[e.raw],e.a.encoding) end
      elseif e.module==peg and e.op=="Compile" then
        assert(names[e.raw]=="grammar","Compile requires a grammar")
        names[f.a.name]="parser"
        rhs=function(env) return env[e.raw] end
      elseif e.module==peg and e.op=="Parse" then
        assert(names[e.a.parser]=="parser" and names[e.raw]=="string","Parse requires a parser and source")
        names[f.a.name]="result"
        rhs=function(env) return peg.parse(env[e.a.parser],env[e.raw]) end
      elseif e.evaluate then
        names[f.a.name]="value"
        rhs=e.evaluate
      else error("unsupported expression "..e.head) end
      steps[#steps+1]=function(env) env[f.a.name]=rhs(env) end
    elseif f.op=="If" then
      local cond,arm=f.kids[1],f.kids[2]
      assert(#f.kids==2 and cond.module==def.module and cond.op=="Condition" and arm.module==def.module and arm.op=="Then","expected Condition and Then")
      local fail=arm.kids[1]
      assert(#arm.kids==1 and fail.module==def.module and fail.op=="Raise","expected Raise in Then")
      assert(names[cond.raw:match("^([%w_]+)%.failed$")]=="result","invalid condition")
      assert(names[fail.raw:match("^([%w_]+)%.error$")]=="result","invalid error expression")
      steps[#steps+1]=function(env)
        if lookup(env,cond.raw) then error((fail.a.type or "Error")..": "..lookup(env,fail.raw)) end
      end
    elseif f.op=="Return" then
      assert(resulttype,"Returns must precede Return")
      local scalar=({String="string",Number="number",Boolean="boolean"})[resulttype]
      local expr=f.kids[1]
      if scalar then
        assert((#f.kids==1 and expr.evaluate) or (#f.kids==0 and names[f.raw]),"expected return binding or expression")
      else
        assert(#f.kids==0 and names[f.raw:match("^([%w_]+)%.value$")]=="result","expected parse result value")
      end
      returned=true
      steps[#steps+1]=function(env)
        local value
        if expr then value=expr.evaluate(env) else value=lookup(env,f.raw) end
        assert(not scalar or type(value)==scalar,"return value does not match "..resulttype)
        return value
      end
    else error("unexpected statement "..f.op) end
  end
  assert(resulttype and returned,"incomplete procedure signature or body")
  return {parameters=parameters,parameter=parameter,resulttype=resulttype,document=markup and resulttype==markup..".Document",call=function(input,globals,values)
    local env={}
    for name,value in pairs(globals) do env[name]=value end
    env.__tilly_frames={}
    if parameter then env[parameter]=input end
    if values then for i,name in ipairs(parameters) do env[name]=values[i] end end
    local ok,result=pcall(function()
      for _,step in ipairs(steps) do
        local value=step(env)
        if value~=nil then return value end
      end
    end)
    for _,frame in pairs(env.__tilly_frames) do modules["std.system.env"].release(frame) end
    if not ok then error(result) end
    return result
  end}
end
return {forms=forms,plan=plan,
  bodies={Define=true,Let=true,If=true,Then=true},
  options={Define={name="string", inherit="boolean"},Param={name="string",type="string"},
           Returns={type="string"},Let={name="string"},Raise={type="string"}}}
