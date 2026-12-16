-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setcolorspace/index.html sha256=d50bf7d7d290f6d95152d53b01f62759b8c4c4e3141f26c547a8651eb9dcc244
{!PSCommand#apply:"setcolorspace"}
{!PSStack:"colorspace ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local space, err = vm.graphics.parse_space(s[n])
  if not space then return nil, err end
  vm.graphics.install_space(space)
  s[n] = nil
  return true
end
return {name = "setcolorspace", apply = apply}
