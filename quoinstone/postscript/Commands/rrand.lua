-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rrand/index.html sha256=7e99ade65e9f23744386e0f39d65f11df37f40041a9ac5b664652f8fea4c2326
{!PSCommand#apply:"rrand"}
{!PSStack:"-> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.ps_random_state or 1
  return true
end
return {name = "rrand", apply = apply}
