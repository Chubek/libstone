-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/clear/index.html sha256=2587c8c808aa5c31fd0116ea6e6698b92beba33324d8d1446408ec6b86a6f465
{!PSCommand#apply:"clear"}
{!PSStack:"any1 ... anyn -> --"}
local function apply(vm)
  local s = vm.stack
  for i = #s, 1, -1 do s[i] = nil end
  return true
end
return {name = "clear", apply = apply}
