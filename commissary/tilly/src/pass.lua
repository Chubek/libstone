local aliases={G=modules["std.system.core"]}
local packs={}
local defaults={Proc="std.imperative.proc",Env="std.system.env",Type="std.types.core",
  Expr="std.expr.arithmetic",SExpr="std.data.sexpr"}
for name in preludes:gmatch("[^,]+") do
  if defaults[name] then aliases[name]=modules[defaults[name]]
  else packs[#packs+1]=assert(modules["symbols.literals."..name],"unknown prelude "..name) end
end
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
  for _,part in ipairs(modules["std.types.core"].split(s)) do
    local key,value=part:match("^%s*([%a_][%w_]*)%s*:%s*(.-)%s*$")
    assert(key and value~="" and out[key]==nil,"invalid or duplicate named argument "..part)
    if value:match("^[%w_]+:") or (key=="type" and value:find("(",1,true)) then out[key]=value
    else out[key]=decode(value) end
  end
  return out
end
local function resolve(f)
  local ns,op=f.head:match("^([%w_]+):([%w_]+)$")
  f.module=assert(aliases[ns],"unimported namespace "..ns.." at byte "..f.offset)
  assert(f.module.forms[op],"unknown form "..f.head.." at byte "..f.offset)
  f.op=op
  local call=f.module==modules["std.imperative.proc"] and op=="Call"
  local types=modules["std.types.core"]
  local istype=f.module==types
  local member=f.op=="AddField" or f.op=="AddVariant"
  if istype then
    if member or op=="New" or op=="NewEnv" then f.a=arguments(f.args) else f.a={} end
    for _,child in ipairs(f.kids) do
      if op=="New" and f.a.kind=="alias" then
        assert(child.head:match("^([%w_]+):")==ns and #child.kids==0,"expected aliased type")
      else
        resolve(child)
        assert(child.member,"expected a type member")
      end
    end
    if member then f.member=true else f.evaluate=types.declare(f,ns) end
    return
  end
  f.a=call and {} or arguments(f.args)
  if f.module==modules["std.system.env"] and f.a.type then
    local qualifier=f.a.type:match("^([%w_]+):")
    if qualifier then assert(aliases[qualifier]==types,"unimported type namespace "..qualifier) end
    f.type_ns=qualifier or "Type"
  end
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
    f.prelude_expr=modules["std.expr.arithmetic"]
    f.evaluate=f.module.lower(f)
  elseif not (f.module.raw and f.module.raw[op]) and op~="Literal" and op~="Regex" and op~="Until" then
    f.raw=trim(f.raw):gsub(";%s*$","")
  end
end
local declaration=table.remove(forms,1)
assert(declaration and declaration.head=="G:Declare","first expression must be G:Declare")
local header=trim(declaration.args)
local kind,alias=header:match("^([%a]+)%s+as%s+([%a_][%w_]*)$")
kind=kind or header:match("^([%a]+)")
local function identifier(s)
  assert(type(s)=="string" and s:match("^[%a_][%w_]*$"),"invalid identifier "..tostring(s))
  return s
end
local function qualified(s)
  assert(s~="" and not s:match("^%.") and not s:match("%.$") and not s:find("..",1,true),"invalid qualified name "..s)
  for part in s:gmatch("[^.]+") do identifier(part) end
  return s
end
local exports={}
local function export(name,what)
  assert(not exports[name],"duplicate interface declaration "..name)
  exports[name]=what
end
local function interface(form,parent,prefix)
  local ns,op=form.head:match("^([%w_]+):([%w_]+)$")
  assert(ns==alias and trim(form.raw)=="","invalid interface form "..form.head)
  local name,role
  if not parent and op=="DeclareEnv" then
    name=arguments(form.args).name
    role="environment"
  elseif not parent and op=="DeclarePackage" then
    local root,dir= form.args:match("^%s*root%s*:%s*([%w_]+)%s*,%s*dir%s*:%s*(.-)%s*$")
    assert(root and dir~="","expected package root and directory")
    name=root
    role="package "..dir
  elseif parent=="DeclarePackage" and (op=="DeclarePackage" or op=="DeclareModule") then
    name=trim(form.args)
    role=op=="DeclareModule" and "module" or "package"
  elseif parent=="DeclareEnv" and (op=="AddSymbol" or op=="AddType") then
    name=trim(form.args)
    role=op=="AddType" and "type" or "symbol"
  else error("invalid interface nesting for "..form.head) end
  local path=prefix.."."..identifier(name)
  export(path,role)
  for _,child in ipairs(form.kids) do interface(child,op,path) end
end
if kind=="Interface" or kind=="Module" then
  assert(alias or header==kind,"malformed file declaration")
  assert(#declaration.kids==0,"expected qualified file name")
  local name=qualified(trim(declaration.raw))
  if kind=="Interface" then
    alias=alias or "Intf"
    for _,form in ipairs(forms) do interface(form,nil,name) end
    forms={}
  else assert(not alias,"Module takes a qualified name") end
  if inspecting then
    local lines={}
    for path,role in pairs(exports) do lines[#lines+1]=role.." "..path end
    table.sort(lines)
    table.insert(lines,1,kind.." "..name)
    if kind=="Interface" then return table.concat(lines,"\n").."\n" end
  end
  assert(checking or inspecting,"only Program files can run")
else
  assert(kind=="Program","unknown file kind "..tostring(kind))
  assert(manifest_json~="", "Program requires a YAML manifest")
  local options=arguments(assert(header:match("^Program%s*,%s*(.+)$"),"expected Program type and specs"))
  assert(options.type=="CLI" and options.specs=="YAML","expected type: CLI, specs: YAML")
  for key in pairs(options) do assert(key=="type" or key=="specs","unknown Program option "..key) end
end

for _,f in ipairs(forms) do
  assert(f.head~="G:Declare","duplicate G:Declare")
  if f.head=="G:Import" then
    local original,renamed=trim(f.args):match("^([%a_][%w_]*)%s+as%s+([%a_][%w_]*)$")
    local name=renamed or trim(f.args)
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
    assert(not f.member,"type member requires enclosing declaration")
    if f.evaluate then
      if not f.typevalue then statements[#statements+1]=f.evaluate end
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
modules["std.types.core"].finish()
local web
if site then web=site.module.website(site,procedures) end
if inspecting then return (kind=="Program" and manifest_json or kind.." "..trim(declaration.raw)).."\n" end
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
