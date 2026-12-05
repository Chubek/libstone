local forms={Define=true,Param=true,Returns=true,Let=true,If=true,Condition=true,Then=true,Raise=true,Return=true}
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
    elseif f.module~=def.module then error("invalid procedure form "..f.head)
    elseif f.op=="Param" then
      assert(not parameter and f.a.type=="String","expected one String parameter")
      require_name(f.a.name)
      parameter=f.a.name
      names[parameter]="string"
    elseif f.op=="Returns" then
      assert(not resulttype and f.a.type==markup..".Document","expected Document return type")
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
      assert(names[f.raw:match("^([%w_]+)%.value$")]=="result","expected parse result value")
      returned=true
      steps[#steps+1]=function(env) return lookup(env,f.raw) end
    else error("unexpected statement "..f.op) end
  end
  assert(parameter and resulttype and returned,"incomplete procedure signature or body")
  return function(input)
    local env={}
    env[parameter]=input
    for _,step in ipairs(steps) do
      local result=step(env)
      if result~=nil then return result end
    end
  end
end
return {forms=forms,plan=plan,
  bodies={Define=true,Let=true,If=true,Then=true},
  options={Define={name="string", inherit="boolean"},Param={name="string",type="string"},
           Returns={type="string"},Let={name="string"},Raise={type="string"}}}
