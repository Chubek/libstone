-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/gstate/index.html sha256=61d732dd370eb4d9d98f3a9722f93ceb2051ea14ad450988578a35711a38e5cc
{!PSCommand#apply:"gstate"}
{!PSStack:"-> gstate"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  local state, err = vm.graphics.snapshot(vm.currentglobal)
  if not state then return nil, err end
  local obj = vm.composite_new("gstate", 0)
  obj.data[1] = state
  s[n + 1] = obj
  return true
end
return {name = "gstate", apply = apply}
