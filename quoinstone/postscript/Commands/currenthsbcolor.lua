-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currenthsbcolor/index.html sha256=e4d94127f55ab0a4926ab666f4d6188bda5de6ec50bde133e9f6e5fe7af6d627
{!PSCommand#apply:"currenthsbcolor"}
{!PSStack:"-> hue saturation brightness"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n + 3 > vm.limit then return nil, "stackoverflow" end
  local h, saturation, brightness = vm.graphics.hsb_color()
  if h == nil then return nil, saturation end
  s[n + 1], s[n + 2], s[n + 3] = h, saturation, brightness
  return true
end
return {name = "currenthsbcolor", apply = apply}
