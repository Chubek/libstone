local M={forms={New=true,NewEnv=true,AddVariant=true,AddField=true}}
local scopes={global={}}
local references={}
local function ident(s)
  assert(type(s)=="string" and s:match("^[%a_][%w_]*$"),"invalid type identifier")
  return s
end
for _,k in ipairs({"Int8","Int16","Int32","Int64","UInt8","UInt16","UInt32","UInt64","USize",
                   "Float32","Float64","String","Char","Boolean","Array","Vector","Tuple","Callable","CodeChunk"}) do
  M.forms[k]=true
end
function M.split(s)
  if not s:find(",",1,true) then return s=="" and {} or {s} end
  if not s:find("(",1,true) and not s:match('"[^"]*,[^"]*"') then
    local parts={}
    for part in (s..","):gmatch("(.-),") do parts[#parts+1]=part end
    return parts
  end
  local out,depth,start,quoted={},0,1,false
  for i=1,#s do
    local c=s:sub(i,i)
    if c=='"' then quoted=not quoted
    elseif not quoted then
      if c=="(" then depth=depth+1 elseif c==")" then depth=depth-1
      elseif c=="," and depth==0 then out[#out+1]=s:sub(start,i-1); start=i+1 end
      assert(depth>=0,"unexpected closing parenthesis")
    end
  end
  assert(depth==0 and not quoted,"unbalanced arguments")
  if #s>0 then out[#out+1]=s:sub(start) end
  return out
end
local function resolve(text,scope,ns)
  local name,tail=text:match("^%s*([%w_:]+)%s*(.-)%s*$")
  assert(name,"type expression required")
  local prefix,localname=name:match("^([%w_]+):([%w_]+)$")
  if prefix then assert(prefix==ns,"unknown type qualifier "..prefix); name=localname end
  local t={name=name,items={},scope=scope}
  local fields={}
  if tail~="" then
    local args=assert(tail:match("^%((.*)%)$"),"invalid type arguments")
    for _,part in ipairs(M.split(args)) do
      local key,val=part:match("^%s*([%l][%w_]*)%s*:%s*(.-)%s*$")
      if key then assert(not fields[key],"duplicate type argument "..key); fields[key]=val
      else t.items[#t.items+1]=resolve(part,scope,ns) end
    end
  end
  local function take(k)
    local v=fields[k]; fields[k]=nil; return v
  end
  if name=="Array" or name=="Vector" then
    t.element=resolve(assert(take("contains"),"contains required"),scope,ns)
    if name=="Array" then t.size=tonumber(take("size")); assert(t.size and t.size>=0 and t.size%1==0,"invalid array size") end
  elseif name=="Callable" then t.result=resolve(assert(take("returns"),"returns required"),scope,ns)
  elseif name=="String" or name=="Char" then
    t.encoding=take("encoding") or "UTF-8"
    assert(t.encoding=="UTF-8" or t.encoding=="UTF-16" or t.encoding=="ASCII","unsupported encoding")
  elseif name=="CodeChunk" then
    t.language=take("language"); t.binary=take("binary") or "false"
    if t.language then assert(t.language:match('^"[^"]+"$'),"expected quoted language") end
    assert(t.binary=="true" or t.binary=="false","invalid binary flag")
  elseif not M.forms[name] then
    assert(ident(name) and tail=="","invalid named type")
    t.named=true
    references[#references+1]=t
  else assert(name~="New" and name~="NewEnv" and name~="AddVariant" and name~="AddField","expected type") end
  assert(next(fields)==nil,"unknown type argument")
  assert(#t.items==0 or name=="Tuple" or name=="Callable","unexpected positional type")
  return t
end
function M.parse(s,env,ns)
  return resolve(s,assert(scopes[env or "global"],"unknown type environment"),ns or "Type")
end
local function lookup(scope,name)
  while scope do
    if scope[name] then return scope[name] end
    scope=scope[0]
  end
end
function M.finish()
  for _,ref in ipairs(references) do
    local seen={}
    while ref and ref.named do
      local decl=assert(lookup(ref.scope,ref.name),"undefined type "..ref.name)
      assert(not seen[decl],"cyclic alias "..ref.name)
      seen[decl]=true
      ref=decl.alias
    end
  end
end
function M.accept(t,v,depth)
  if not t then return true end
  depth=(depth or 0)+1
  assert(depth<128,"recursive type limit")
  local n=t.name
  if t.named then
    local d=assert(lookup(t.scope,n),"undefined type "..n)
    if d.alias then return M.accept(d.alias,v,depth) end
    if type(v)~="table" then return false end
    if d.kind=="sum" then return d.members[v.tag]~=nil and M.accept(d.members[v.tag].type,v.payload,depth) end
    for k,m in pairs(d.members) do if not M.accept(m.type,v[k],depth) then return false end end
    return true
  end
  if n=="Float32" or n=="Float64" then return type(v)=="number" end
  if n=="Boolean" then return type(v)=="boolean" end
  if n=="Callable" then return type(v)=="function" end
  if n=="CodeChunk" then return type(v)=="string" end
  if n=="String" or n=="Char" then
    if type(v)~="string" then return false end
    if t.encoding=="ASCII" then
      for i=1,#v do if v:byte(i)>127 then return false end end
    end
    local len=utf8.len(v)
    return len~=nil and (n=="String" or len==1)
  end
  if n=="Array" or n=="Vector" or n=="Tuple" then
    if type(v)~="table" or (t.size and #v~=t.size) or (n=="Tuple" and #v~=#t.items) then return false end
    for i=1,#v do if not M.accept(t.element or t.items[i],v[i],depth) then return false end end
    return true
  end
  if type(v)~="number" or math.type(v)~="integer" then return false end
  local bits=tonumber(n:match("%d+$")) or 64
  if n:sub(1,1)=="U" then return v>=0 and (bits==64 or v<2^bits) end
  return bits==64 or (v>=-2^(bits-1) and v<2^(bits-1))
end
function M.declare(f,ns)
  local a=f.a
  if f.op=="NewEnv" then
    local name=ident(a.name)
    assert(not scopes[name],"duplicate type environment")
    scopes[name]={[0]=assert(scopes[a.inherits or "global"],"unknown inherited type environment")}
  elseif f.op=="New" then
    local scope=assert(scopes[a.env or "global"],"unknown type environment")
    local term=ident(a.term)
    assert(not scope[term],"duplicate type "..term)
    local d={kind=a.kind,members={}}
    if a.kind=="alias" then
      if #f.kids==1 then
        local child=f.kids[1]
        d.alias=resolve(child.head.."("..child.args..")",scope,ns)
      else
        assert(#f.kids==0,"alias requires one type")
        d.alias=resolve(f.raw,scope,ns)
      end
    else
      assert((a.kind=="sum" or a.kind=="product") and #f.kids>0,"invalid type declaration")
      for _,child in ipairs(f.kids) do
        assert(child.module==M and child.op==(a.kind=="sum" and "AddVariant" or "AddField"),"invalid type member")
        local m=child.a
        assert(not d.members[ident(m.tag)],"duplicate type member")
        d.members[m.tag]={type=resolve(assert(m.payload or m.type,"member type required"),scope,ns),mut=m.mut or false}
      end
    end
    scope[term]=d
  else
    assert(f.op~="AddVariant" and f.op~="AddField","type member requires enclosing declaration")
    local descriptor=M.parse(f.op.."("..f.args..")",nil,ns)
    f.typevalue=true
    return function() return descriptor end
  end
  return function() end
end
return M
