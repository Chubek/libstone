-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentdash/index.html sha256=3eb9946de9ebb4073e31e6938d6b0c5b8afc4ca2d947c7c4cfbc7f319464c6e3
{!PSCommand#apply:"currentdash"}
{!PSStack:"-> array offset"}
local function apply(vm)
  local s, n, state = vm.stack, #vm.stack, vm.graphics.current
  if vm.limit and n + 2 > vm.limit then return nil, "stackoverflow" end
  local a = state.dash
  if not a then a = vm.composite_new("array", 0) end
  s[n + 1], s[n + 2] = a, state.dash_offset or 0
  return true
end
return {name = "currentdash", apply = apply}
