-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setpattern/index.html sha256=70eccd71c74c0cc416ec3e5bd9ca856ff90896786a687835b8918175ec95547e
{!PSCommand#apply:"setpattern"}
{!PSStack:"pattern ->"}
{!PSStack:"components pattern ->"}
local function apply(vm)
  return vm.graphics.set_color(true)
end
return {name = "setpattern", apply = apply}
