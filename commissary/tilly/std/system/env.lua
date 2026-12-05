local global={slots={}, count=0}
local named={global=global}
local banks={}
local registers={}
for _,family in ipairs({"A","B","C","D"}) do
  for _,name in ipairs({"R"..family.."X","E"..family.."X",family.."X",family.."L"}) do
    registers["%"..name]=family
  end
end
for _,family in ipairs({"SI","DI","BP","SP"}) do
  for _,name in ipairs({"R"..family,"E"..family,family,family.."L"}) do registers["%"..name]=family end
end
for i=8,15 do
  for _,suffix in ipairs({"","D","W","B"}) do registers["%R"..i..suffix]="R"..i end
end
local function clone(x,seen)
  if type(x)~="table" then return x end
  seen=seen or {}
  if seen[x] then return seen[x] end
  local y={}
  seen[x]=y
  for k,v in pairs(x) do y[k]=clone(v,seen) end
  return y
end
local function find(e,k)
  while e do
    if e.slots[k] then return e.slots[k] end
    if e.system then
      local v=tilly_getenv(k)
      if v~=nil then return {value=v} end
    end
    e=e.parent
  end
end
local types=modules["std.types.core"]
local function checked(t,v)
  assert(types.accept(t,v),"environment value type mismatch")
  return v
end
local function read(s)
  assert(s,"undefined slot")
  if s.target then return checked(s.annotation,read(s.target)) end
  if s.storage then return checked(s.annotation,read(s.storage)) end
  if s.bank then return checked(s.annotation,banks[s.bank] & s.mask) end
  if s.pending then
    assert(not s.busy,"cyclic lazy slot")
    s.busy=true
    local ok,v=pcall(s.pending)
    s.busy=false
    assert(ok,v)
    s.value=v
    s.pending=nil
  end
  return checked(s.annotation,s.value)
end
local function assign(slot,value)
  checked(slot.annotation,value)
  if slot.target then return assign(slot.target,value) end
  if slot.storage then return assign(slot.storage,value) end
  if slot.bank then
    banks[slot.bank]=(banks[slot.bank] & ~slot.mask) | (value & slot.mask)
  else
    slot.pending=nil
    slot.value=value
  end
end
local function unborrow(s)
  if not s.borrow then return end
  if s.mut then s.target.lock=nil
  else
    s.target.readers=s.target.readers-1
    if s.target.readers==0 then s.target.readers=nil end
  end
end
local function release(e)
  for _,s in pairs(e.slots) do
    unborrow(s)
  end
end
local function put(e,k,s)
  assert(type(k)=="string" and #k>0,"missing destination")
  local old=e.slots[k]
  if old then
    assert(old.mut and not old.lock and not old.readers,"immutable or borrowed destination "..k)
    assign(old,read(s))
  else
    assert(not e.size or e.count<e.size,"environment capacity exceeded")
    e.slots[k]=s
    e.count=e.count+1
  end
end
local function bind_alias(e,k,s)
  local old=e.slots[k]
  if old then
    assert(old.mut and not old.lock and not old.readers,"cannot replace alias destination")
    unborrow(old)
    e.slots[k]=s
  else put(e,k,s) end
end
local function expression(f,env,e)
  if f.kids[1] then return f.kids[1].evaluate(env) end
  local raw=f.raw:match("^%s*(.-)%s*$")
  local s=find(e,raw)
  if s then return read(s) end
  if env[raw]~=nil then return env[raw] end
  return f.decode(raw)
end
local kinds={slot=true,register=true,reference=true,pointer=true,box=true,cell=true,type=true}
local function lower(f)
  local a,op=f.a,f.op
  if op=="OnError" then
    return function(env) for _,child in ipairs(f.kids) do child.evaluate(env) end end
  end
  if op=="Create" then assert(not a.onstack or (a.size and a.size>0),"stack environment requires positive size") end
  local storage=a.storage or (op=="Let" and kinds[a.type] and a.type) or "slot"
  local annotation
  if a.type and not (op=="Let" and kinds[a.type]) then annotation=types.parse(a.type,a.typeenv,f.type_ns) end
  if op=="Let" then assert(a.name and kinds[storage],"invalid slot declaration") end
  if op=="Register" then assert(registers[a.register] and a.alias,"invalid register alias") end
  if op=="Copy" or op=="Borrow" or op=="Boxify" or op=="GetPointer" then assert(a.dest,"destination required") end
  for _,k in ipairs(f.kids) do assert(k.evaluate,"expected executable form") end
  return function(env)
    local frames=env.__tilly_frames or {}
    env.__tilly_frames=frames
    local e=assert(frames[a.env] or named[a.env] or (not a.env and env.__tilly_current) or (not a.env and global),"unknown environment")
    if op=="Create" then
      local parent=a.inherit or "global"
      local fresh={slots={},count=0,size=a.size,system=parent=="system"}
      if not fresh.system then
        local base=assert(frames[parent] or named[parent],"unknown inherited environment")
        if a.isolated then fresh.parent=clone(base) else fresh.parent=base end
      end
      local name=a.name or "local"
      local registry=a.onstack and frames or named
      assert(not registry[name],"duplicate environment "..name)
      local prev=env.__tilly_current
      env.__tilly_current=fresh
      registry[name]=fresh
      local handler
      local ok,err=pcall(function()
        for _,k in ipairs(f.kids) do if k.op=="OnError" then handler=k end end
        for _,k in ipairs(f.kids) do if k~=handler then k.evaluate(env) end end
      end)
      env.__tilly_current=prev
      if not ok then
        registry[name]=nil
        release(fresh)
        if handler then handler.evaluate(env) else error(err) end
      end
    elseif op=="Get" then
      local s=find(e,f.raw)
      if s then return read(s) end
      if not a.env then return tilly_getenv(f.raw) or a.default or "" end
      return a.default
    elseif op=="Register" then
      local width=a.wordsize or 32
      assert(width==8 or width==16 or width==32 or width==64,"invalid register width")
      local bank=registers[a.register]
      banks[bank]=banks[bank] or 0
      checked(annotation,banks[bank] or 0)
      put(e,a.alias,{annotation=annotation,bank=bank,mask=width==64 and -1 or ((1 << width)-1),mut=true})
    elseif op=="Let" then
      local s={kind=storage,annotation=annotation,mut=a.mut==true}
      if s.kind=="pointer" or s.kind=="reference" then
        s.target=assert(find(e,f.raw),"unknown reference target")
        assert(not s.mut or s.target.mut,"immutable target")
      elseif a.eval==false then s.pending=function() return expression(f,env,e) end
      else s.value=expression(f,env,e) end
      if s.kind=="box" or s.kind=="cell" then
        s={kind=s.kind,mut=s.mut,storage=s}
      elseif s.kind=="register" then
        assert(type(read(s))=="number","register slot requires a number")
      end
      s.annotation=annotation
      if not s.pending and a.eval~=false then read(s) end
      put(e,a.name,s)
    elseif op=="DerefPointer" or op=="GetPointer" then
      local ok,result=pcall(function()
        local s=assert(find(e,a.ptr or a.source or a.dest),"unknown pointer operand")
        if op=="DerefPointer" then assert(s.kind=="pointer","expected pointer"); return read(s) end
        assert(a.const~=false or s.mut,"immutable target")
        checked(annotation,read(s))
        local pointer={annotation=annotation,kind="pointer",target=s,mut=a.const==false}
        if (a.source or a.ptr)~=a.dest and (a.source or a.ptr) then bind_alias(e,a.dest,pointer)
        else e.slots[a.dest]=pointer end
      end)
      if ok then return result end
      if #f.kids==0 then error(result) end
      for _,k in ipairs(f.kids) do k.evaluate(env) end
    elseif op=="Borrow" then
      local s=assert(find(e,f.raw),"unknown borrow target")
      assert(not s.lock and (not a.mut or (s.mut and not s.readers)),"borrow conflict")
      assert(a.dest~=f.raw,"borrow requires a distinct destination")
      checked(annotation,read(s))
      bind_alias(e,a.dest,{annotation=annotation,kind="reference",target=s,borrow=true,mut=a.mut==true})
      if a.mut then s.lock=true else s.readers=(s.readers or 0)+1 end
    else
      local v=expression(f,env,e)
      local source=find(e,f.raw)
      local copied={kind="slot",value=a.deep and clone(v) or v,mut=true}
      if op=="Boxify" then copied={kind="box",storage=copied,mut=true}
      elseif source and source.storage then
        copied={kind=source.kind,storage=a.deep and clone(source.storage) or source.storage,mut=true}
      end
      copied.annotation=annotation
      checked(annotation,v)
      put(e,a.dest,copied)
    end
  end
end
return {release=release,forms={OnError=true,Create=true,Let=true,Copy=true,Borrow=true,GetPointer=true,DerefPointer=true,
               Boxify=true,Register=true,Get=true}, children=true,lower=lower,registers=registers,
  options={Create={name="string",inherit="string",isolated="boolean",onstack="boolean",size="number"},
    Let={storage="string",typeenv="string",env="string",name="string",mut="boolean",type="string",eval="boolean"},
    Copy={type="string",typeenv="string",env="string",dest="string",deep="boolean"},Borrow={type="string",typeenv="string",env="string",dest="string",mut="boolean"},
    GetPointer={type="string",typeenv="string",env="string",dest="string",source="string",const="boolean"},
    DerefPointer={env="string",ptr="string"},Boxify={type="string",typeenv="string",env="string",dest="string"},
    Register={type="string",typeenv="string",env="string",alias="string",register="string",wordsize="number"},Get={env="string",default="string"}}}
