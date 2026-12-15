-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setglobal/index.html sha256=477138ede581f14ea68d34a14ba809c00db87adf99d336d646159df4143749a7
{!PSCommand#apply:"setglobal"}
{!PSStack:"bool ->"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 1 then return nil, "stackunderflow" end
  if type(s[top]) ~= "boolean" then return nil, "typecheck" end
  vm.currentglobal = s[top]
  s[top] = nil
  return true
end
return {name = "setglobal", apply = apply}
