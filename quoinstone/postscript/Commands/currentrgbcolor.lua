-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentrgbcolor/index.html sha256=1dc013ba301c1d6d562c1ad8d43a2a3308465483f4ccb64df5d7a3505dde8af2
{!PSCommand#apply:"currentrgbcolor"}
{!PSStack:"-> red green blue"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n + 3 > vm.limit then return nil, "stackoverflow" end
  local r, g, b = vm.graphics.rgb_color()
  if r == nil then return nil, g end
  s[n + 1], s[n + 2], s[n + 3] = r, g, b
  return true
end
return {name = "currentrgbcolor", apply = apply}
