local aliases = {
  Env=modules["std.system.env"],
  G=modules["std.system.core"],
  Expr=modules["std.expr.arithmetic"],
  SExpr=modules["std.data.sexpr"]
}
local packs={modules["symbols.literals.booleans"],modules["symbols.literals.string"],
             modules["symbols.literals.integer"]}
local procedures, reverse, statements = {}, {}, {}
local site
local function trim(s) return (s:gsub("^%s+",""):gsub("%s+$","")) end
local function decode(s)
  if modules["std.system.env"].registers[s] then return s end
  for _,pack in ipairs(packs) do
    local v=pack.decode(s)
    if v~=nil then return v end
  end
  assert(s:match("^[%a_][%w_.]*$") or s:match("^Length%([%w_]+%)$"),"unrecognized argument "..s)
  return s
end
local function arguments(s)
  local out={}
  while #s>0 do
    local key,rest=s:match("^%s*([%a_][%w_]*)%s*:%s*(.*)$")
    assert(key,"invalid named arguments: "..s)
    local value=rest:match('^("[^"]*")') or rest:match("^([^,]+)")
    assert(value and out[key]==nil,"missing or duplicate argument "..key)
    out[key]=decode(trim(value))
    s=trim(rest:sub(#value+1))
    if #s>0 then
      assert(s:sub(1,1)==",","expected comma")
      s=trim(s:sub(2))
      assert(#s>0,"trailing comma")
    end
  end
  return out
end
local function resolve(f)
  local ns,op=f.head:match("^([%w_]+):([%w_]+)$")
  f.module=assert(aliases[ns],"unimported namespace "..ns.." at byte "..f.offset)
  assert(f.module.forms[op],"unknown form "..f.head.." at byte "..f.offset)
  f.op=op
  local call=f.module==modules["std.imperative.proc"] and op=="Call"
  f.a=call and {} or arguments(f.args)
  f.decode=decode
  for _,child in ipairs(f.kids) do resolve(child) end
  local allowed=(f.module.options or {})[op] or {}
  for key,val in pairs(f.a) do
    local expected=assert(allowed[key],"unknown argument "..key.." on "..f.head.." at byte "..f.offset)
    assert(expected=="expression" or type(val)==expected,"invalid "..key.." on "..f.head)
  end
  if f.module.bodies and f.module.bodies[op] then
    assert(f.raw=="","expected nested forms in "..f.head)
  end
  if call then
    local name=trim(f.args)
    f.evaluate=function(env)
      local procedure=assert(procedures[name],"unknown procedure "..name)
      local values={}
      for _,child in ipairs(f.kids) do values[#values+1]=child.evaluate(env) end
      if #f.kids==0 and trim(f.raw)~="" then
        for word in f.raw:gmatch("[^,]+") do
          local key=trim(word)
          local v=env[key]
          if v==nil then v=decode(key) end
          values[#values+1]=v
        end
      end
      assert(#values==#procedure.parameters,"procedure argument count mismatch")
      return procedure.call(values[1],env,values)
    end
  elseif f.module.lower then
    assert(f.module.children or #f.kids==0,"expected raw payload in "..f.head)
    f.system_core=aliases.G
    f.prelude_expr=aliases.Expr
    f.evaluate=f.module.lower(f)
  elseif not (f.module.raw and f.module.raw[op]) and op~="Literal" and op~="Regex" and op~="Until" then
    f.raw=trim(f.raw):gsub(";%s*$","")
  end
end
for _,f in ipairs(forms) do
  if f.head=="G:Import" then
    local name=trim(f.args)
    local path=trim(f.raw)
    assert(name:match("^[%a_][%w_]*$") and name~="G" and (not aliases[name] or aliases[name]==modules[path]),"invalid or duplicate import "..name)
    local m=assert(modules[path],"unknown module "..path)
    assert(m.forms,"expected a form library")
    aliases[name]=m
    reverse[path]=name
  elseif f.head=="G:Symbol" then
    local spec=arguments(f.args)
    local pattern="^"..assert(spec.pattern,"symbol pattern required").."$"
    assert(spec.name,"symbol name required")
    string.match("",pattern)
    packs[#packs+1]={decode=function(value) if value:match(pattern) then return value end end}
  elseif f.head=="G:SymbolPack" then
    assert(f.args:match("^%s*scope%s*:%s*global%s*$"),"expected global symbol pack")
    local m=assert(modules[trim(f.raw)],"unknown symbol pack "..f.raw)
    assert(m.decode,"expected a symbol pack")
    packs[#packs+1]=m
  else
    resolve(f)
    if f.evaluate then
      statements[#statements+1]=f.evaluate
    elseif f.module.website then
      assert(not site,"one HTTP website per program")
      site=f
    else
      assert(f.module.plan and f.op=="Define","expected a procedure definition")
      local name=assert(f.a.name,"procedure name required")
      assert(not procedures[name],"duplicate procedure "..name)
      procedures[name]=f.module.plan(f,modules["std.parsers.peg"],modules["std.io.file"],reverse["std.ir.markup"])
    end
  end
end
local web
if site then web=site.module.website(site,procedures) end
if checking then
  if web then web(true,{}) end
  return true
end
assert(not daemonizing or web,"daemon requires an HTTP Serve form")
assert(not proc or not web,"a website runs without a CLI procedure argument")
local outputs={}
local function append(value)
  if value~=nil then outputs[#outputs+1]=tostring(value) end
end
local procedure
if proc then procedure=assert(procedures[proc],"unknown procedure "..proc) end
local globals={}
for _,statement in ipairs(statements) do
  local value=statement(globals)
  if value~=nil then tilly_print(tostring(value)) end
end
if web then web(false,globals) end
if procedure then
  if procedure.parameter then assert(#inputs>0,"procedure requires at least one argument")
  else assert(#inputs==0,"procedure takes no arguments"); inputs={false} end
  for _,input in ipairs(inputs) do
    local result=procedure.call(input,globals)
    if procedure.document then result=markup_html(result) end
    append(result)
  end
end
if #outputs==0 then return "" end
return table.concat(outputs,"\n").."\n"
