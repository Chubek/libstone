-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setfont/index.html sha256=8829f4990a294cc75bc9cb1c3936999033421800dc8c6fce6662c45effa97b55
{!PSCommand#apply:"setfont"}
{!PSStack:"font ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  if vm.composite_kind(s[n]) ~= "dict" then return nil, "typecheck" end
  if not vm.font_resources.is_font(s[n]) then return nil, "invalidfont" end
  vm.graphics.current.font, vm.graphics.current.root_font = s[n], nil
  s[n] = nil
  return true
end
return {name = "setfont", apply = apply}
