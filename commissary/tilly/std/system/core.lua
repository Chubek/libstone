local function argv(source)
  local args={}
  local current=""
  local quote, active=nil,false
  local i=1
  while i<=#source do
    local c=source:sub(i,i)
    if c=="\\" and quote~="'" then
      i=i+1
      assert(i<=#source,"incomplete Exec escape")
      current=current..source:sub(i,i)
      active=true
    elseif quote then
      if c==quote then quote=nil else current=current..c end
    elseif c=="'" or c=='"' then quote,active=c,true
    elseif c:match("%s") then
      if active then args[#args+1]=current; current,active="",false end
    else current,active=current..c,true end
    i=i+1
  end
  assert(not quote,"unterminated Exec quote")
  if active then args[#args+1]=current end
  assert(#args>0 and args[1]~="","Exec requires a program")
  return args
end

local function fd(value, env)
  if type(value)=="string" then value=env[value] end
  assert(type(value)=="number","expected a descriptor or descriptor binding")
  return value
end

local calls={
  getpid=function() return tilly_syscall("getpid") end,
  getppid=function() return tilly_syscall("getppid") end,
  getuid=function() return tilly_syscall("getuid") end,
  open=function(f) return tilly_syscall("open",f.raw) end,
  close=function(f,e) return tilly_syscall("close",fd(f.a.fd,e)) end,
  read=function(f,e) return tilly_syscall("read",fd(f.a.fd,e),f.a.count) end,
  write=function(f,e) return tilly_syscall("write",fd(f.a.fd,e),f.raw) end
}

local options={
  SystemCall={name="string", fd="expression", count="number"},
  LoadLib={name="string"},
}
local function lower(f)
  if f.op=="Exec" then
    local args=argv(f.raw)
    return function() return tilly_exec(table.unpack(args)) end
  elseif f.op=="System" then
    assert(f.raw:match("%S"),"System requires a command")
    return function() return tilly_shell(f.raw) end
  elseif f.op=="LoadLib" then
    assert(f.raw:match("%S"),"LoadLib requires a library path or name")
    return function(env)
      local handle=tilly_dlopen(f.raw)
      if f.a.name then env[f.a.name]=handle end
      return handle
    end
  end
  local name=f.a.name or f.raw
  local call=assert(calls[name],"unknown system call "..name)
  if name=="read" or name=="write" or name=="close" then
    assert(f.a.fd~=nil,name.." requires fd")
  end
  if name=="read" then
    assert(f.a.count and f.a.count>=0 and f.a.count<=1048576,"read requires count from 0 to 1048576")
  end
  if name=="open" then assert(f.a.name and f.raw~="","open requires a path") end
  return function(env) return call(f,env) end
end
return {forms={SystemCall=true,LoadLib=true,Exec=true,System=true},
        options=options,lower=lower}
