-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentmiterlimit/index.html sha256=93c4ec589dd501623f1598df62dc1eb43b05f32e4d6b7a80d2ef56104e9b7995
{!PSCommand#apply:"currentmiterlimit"}
{!PSStack:"-> num"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.graphics.current.miterlimit
  return true
end
return {name = "currentmiterlimit", apply = apply}
