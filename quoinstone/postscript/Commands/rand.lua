-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rand/index.html sha256=039daf06dc22b257caa39a6ffc68ab231a292209fc9701ae904abbafe593fae5
{!PSCommand#apply:"rand"}
{!PSStack:"-> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  local state = vm.ps_random_state or 1
  state = (state * 1103515245 + 12345) % 2147483648
  vm.ps_random_state = state
  s[n + 1] = state
  return true
end
return {name = "rand", apply = apply}
