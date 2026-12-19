-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/exec/index.html sha256=b8c5c5e15354ab5d9e1a58512c9193e3a489967922957d19b1c65f4e28235e7a
{!PSCommand#apply:"exec"}
{!PSStack:"any ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local o = s[n]
  if not vm.composite_can_execute(o) then return nil, "invalidaccess" end
  s[n] = nil
  vm.schedule(o)
  return true
end
return {name = "exec", apply = apply}
