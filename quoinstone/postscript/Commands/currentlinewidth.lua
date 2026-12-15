-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentlinewidth/index.html sha256=1e83be94475d17ac9c4cdaafcba025179239816d6194e07ba31aaa5a2400d51a
{!PSCommand#apply:"currentlinewidth"}
{!PSStack:"-> num"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.graphics.current.linewidth
  return true
end
return {name = "currentlinewidth", apply = apply}
