return {forms={Pid=true,ParentPid=true,Uid=true,Exec=true,System=true},
  lower=function(f)
    if f.op=="Exec" or f.op=="System" then return f.system_core.lower(f) end
    local names={Pid="getpid",ParentPid="getppid",Uid="getuid"}
    return function() return tilly_syscall(names[f.op]) end
  end}
