-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/type/index.html sha256=a5835d6d29d368c2d70965dc47afeeec90d76fce835dc9ac3d16d5a3bc04b37e
{!PSCommand#apply:"type"}
{!PSStack:"any -> name"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  s[n] = vm.name_new(vm.type_name(s[n]), true)
  return true
end
return {name = "type", apply = apply}
