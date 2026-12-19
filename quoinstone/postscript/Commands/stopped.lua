-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/stopped/index.html sha256=29ff86241083b1067507e552bd0f4d82a72d80fd8447191c1e099a115d4c02ac
{!PSCommand#apply:"stopped"}
{!PSStack:"any -> bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local o = s[n]
  if not vm.composite_can_execute(o) then
    if n >= vm.limit then return nil, "stackoverflow" end
    s[n + 1] = true
    return true
  end
  s[n] = nil
  vm.execution[#vm.execution+1] = {kind = "stopped"}
  vm.schedule(o)
  return true
end
return {name = "stopped", apply = apply}
