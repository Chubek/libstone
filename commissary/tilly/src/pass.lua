local aliases, packs, procedures, reverse = {}, {}, {}, {}
local function trim(s) return (s:gsub("^%s+",""):gsub("%s+$","")) end
local function decode(s)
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
  f.a=arguments(f.args)
  local allowed=(f.module.options or {})[op] or {}
  for key,val in pairs(f.a) do
    local expected=assert(allowed[key],"unknown argument "..key.." on "..f.head.." at byte "..f.offset)
    assert(expected=="expression" or type(val)==expected,"invalid "..key.." on "..f.head)
  end
  if f.module.bodies and f.module.bodies[op] then
    assert(f.raw=="","expected nested forms in "..f.head)
  end
  if op~="Literal" and op~="Regex" and op~="Until" then
    f.raw=trim(f.raw):gsub(";%s*$","")
  end
  for _,child in ipairs(f.kids) do resolve(child) end
end
for _,f in ipairs(forms) do
  if f.head=="G:Import" then
    local name=trim(f.args)
    local path=trim(f.raw)
    assert(name:match("^[%a_][%w_]*$") and name~="G" and not aliases[name],"invalid or duplicate import "..name)
    local m=assert(modules[path],"unknown module "..path)
    assert(m.forms,"expected a form library")
    aliases[name]=m
    reverse[path]=name
  elseif f.head=="G:SymbolPack" then
    assert(f.args:match("^%s*scope%s*:%s*global%s*$"),"expected global symbol pack")
    local m=assert(modules[trim(f.raw)],"unknown symbol pack "..f.raw)
    assert(m.decode,"expected a symbol pack")
    packs[#packs+1]=m
  else
    resolve(f)
    assert(f.module.plan and f.op=="Define","expected a procedure definition")
    local name=assert(f.a.name,"procedure name required")
    assert(not procedures[name],"duplicate procedure "..name)
    procedures[name]=f.module.plan(f,modules["std.parsers.peg"],modules["std.io.file"],assert(reverse["std.ir.markup"],"import markup library"))
  end
end
if proc then
  local call=assert(procedures[proc],"unknown procedure "..proc)
  local outputs={}
  for _,path in ipairs(inputs) do outputs[#outputs+1]=markup_html(call(path)) end
  return table.concat(outputs,"\n").."\n"
end
return true
