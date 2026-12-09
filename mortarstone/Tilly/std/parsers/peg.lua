local forms={}
for _,name in ipairs({"Define","Compile","Parse","Rule","Ref","Literal","Regex","Until","End",
                      "Any","Sequence","Choice","Capture","Repeat","Not","Action"}) do forms[name]=true end
local function compile(def)
  local rules, descriptions, expressions = {}, {}, {}
  for i,r in ipairs(def.kids) do
    assert(r.module==def.module and r.op=="Rule","expected Grammar:Rule")
    local name=assert(r.a.name,"missing rule name")
    assert(not rules[name],"duplicate rule "..name)
    rules[name]="r"..i
  end
  local start=assert(rules[def.a.start],"undefined start rule")
  local count=0
  local function lower(f)
    assert(f.module==def.module,"expected grammar expression")
    count=count+1
    local id="n"..count
    descriptions[id]=f
    local parts={}
    for _,k in ipairs(f.kids) do parts[#parts+1]={"Ref",lower(k)} end
    local op=f.op
    local body
    if op=="Sequence" or op=="Choice" then
      assert(#parts>0,"empty "..op)
      body={op,parts}
    elseif op=="Capture" or op=="Not" or op=="Repeat" then
      assert(#parts==1,op.." requires one child")
      local item=parts[1]
      if op=="Not" then body={"Not",item}
      elseif op=="Capture" then body=item
      else
        local lo=f.a.min or 0
        local hi=f.a.max
        assert(type(lo)=="number" and lo>=0 and lo<=256,"invalid repeat minimum")
        assert(hi==nil or (type(hi)=="number" and hi>=lo and hi<=256),"invalid repeat maximum")
        local repeated={}
        for i=1,lo do repeated[i]=item end
        if hi then
          for i=lo+1,hi do repeated[i]={"Optional",item} end
        else repeated[#repeated+1]={"Repeat",item} end
        body={"Sequence",repeated}
      end
    else
      assert(#parts==0,"unexpected children of "..op)
      if op=="Ref" then body={"Ref",assert(rules[f.raw],"undefined rule "..f.raw)}
      elseif op=="Literal" then body={"Literal",f.raw}
      elseif op=="Until" then body={"Repeat",{"Sequence",{{"Not",{"Literal",f.raw}},{"Any"}}}}
      elseif op=="Any" or op=="End" then body={op}
      elseif op=="Regex" then
        -- Character classes with simple postfixes, plus escaped CR/LF/TAB.
        local rest=f.raw
        local pieces={}
        while #rest>0 do
          local term=rest:match("^(%[[^%]]+%])") or rest:match("^(\\[rnt])")
          assert(term,"unsupported regex "..f.raw)
          rest=rest:sub(#term+1)
          local suffix=rest:match("^([+*?])") or ""
          rest=rest:sub(#suffix+1)
          local part={term:sub(1,1)=="[" and "Class" or "Literal",term}
          local quantifier=({["+"]="OneOrMore",["*"]="Repeat",["?"]="Optional"})[suffix]
          pieces[#pieces+1]=quantifier and {quantifier,part} or part
        end
        body={"Sequence",pieces}
      else error("invalid grammar expression "..op) end
    end
    expressions[#expressions+1]={id,body}
    return id
  end
  local function bindings(f,names)
    if f.a.bind then
      assert(not names[f.a.bind],"duplicate capture "..f.a.bind)
      names[f.a.bind]=true
    end
    for _,child in ipairs(f.kids) do bindings(child,names) end
  end
  local function check_action(f,names)
    assert(f.module.construct,"expected markup constructor")
    if f.raw~="" then assert(names[f.raw],"unbound action value "..f.raw) end
    if f.op=="Heading" and type(f.a.level)~="number" then
      local key=tostring(f.a.level):match("^Length%(([%w_]+)%)$")
      assert(key and names[key],"unbound heading level")
    end
    if f.op=="Text" then assert(f.raw~="" and #f.kids==0,"Text requires a capture") end
    if f.op=="Link" then assert(names[f.a.href],"unbound link target") end
    if f.a.language then assert(names[f.a.language],"unbound code language") end
    for _,child in ipairs(f.kids) do check_action(child,names) end
  end
  for _,r in ipairs(def.kids) do
    assert(#r.kids==1 or (#r.kids==2 and r.kids[2].op=="Action"),"invalid rule "..r.a.name)
    if #r.kids==2 then
      assert(r.kids[2].module==def.module and #r.kids[2].kids==1,"action requires one constructor")
      local names={}
      bindings(r.kids[1],names)
      check_action(r.kids[2].kids[1],names)
    end
    local id=rules[r.a.name]
    descriptions[id]=r
    local body=lower(r.kids[1])
    expressions[#expressions+1]={id,{"Ref",body}}
  end
  return {handle=peg_compile(expressions,start), descriptions=descriptions}
end
local function parse(parser,input)
  local captures=peg_parse(parser.handle,input)
  if captures:sub(1,1)=="!" then return {failed=true,error="parse mismatch at byte "..captures:sub(2)} end
  local stack={}
  local ordinal=0
  for id,off,len,first in captures:gmatch("(%w+) (%d+) (%d+) (%d+)\n") do
    ordinal=ordinal+1
    local f=parser.descriptions[id]
    local value=input:sub(tonumber(off)+1,tonumber(off)+tonumber(len))
    local children={}
    while #stack>0 and stack[#stack].ordinal>tonumber(first) do
      children[#children+1]=table.remove(stack)
    end
    local env,values={},{}
    for i=#children,1,-1 do
      local c=children[i]
      for k,v in pairs(c.env) do env[k]=v end
      for _,v in ipairs(c.values) do values[#values+1]=v end
    end
    if f.op=="Rule" then
      if f.a.discard then values={}
      elseif f.kids[2] then
        local action=f.kids[2].kids[1]
        values={action.module.construct(action,env)}
      end
      env={}
    elseif f.a.bind then
      if f.op=="Repeat" and #children==0 then env[f.a.bind]={}
      elseif f.op=="Capture" or #values==0 then env[f.a.bind]=value
      elseif #values==1 and f.op~="Repeat" then env[f.a.bind]=values[1]
      else env[f.a.bind]=values end
    end
    stack[#stack+1]={ordinal=ordinal,env=env,values=values}
  end
  assert(#stack==1 and #stack[1].values==1,"start rule must produce one document")
  return {failed=false,value=stack[1].values[1]}
end
return {forms=forms, compile=compile, parse=parse,
  bodies={Define=true,Rule=true,Sequence=true,Choice=true,Repeat=true,Capture=true,Action=true,Not=true},
  options={Define={name="string",start="string"},Rule={name="string",discard="boolean"},
           Repeat={bind="string",min="number",max="number"},Capture={bind="string"},
           Ref={bind="string"},Parse={parser="string"}}}
