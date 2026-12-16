-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentfont/index.html sha256=725783d18ba9876a218e00022cac09a3ab7a7f31a3a0c435a264803dec166ee6
{!PSCommand#apply:"currentfont"}
{!PSStack:"-> font"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n >= vm.limit then return nil, "stackoverflow" end
  local font = vm.graphics.current.font
  if not font then return nil, "invalidfont" end
  s[n + 1] = font
  return true
end
return {name = "currentfont", apply = apply}
