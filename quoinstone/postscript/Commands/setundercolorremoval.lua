-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setundercolorremoval/index.html sha256=75f8d1756b6613cca6c9566e796a37cd4f00d003dda8ca6ae0aef510f62aabfc
{!PSCommand#apply:"setundercolorremoval"}
{!PSStack:"proc ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  if not vm.is_procedure(s[n]) then return nil, "typecheck" end
  vm.graphics.current.undercolor_removal = s[n]
  s[n] = nil
  return true
end
return {name = "setundercolorremoval", apply = apply}
