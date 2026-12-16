-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ufill/index.html sha256=a87c8c53b02f11c3a89aaa7a6be58cb8b42977866682cea7c06f3af9fc25034a
{!PSCommand#apply:"ufill"}
{!PSStack:"userpath ->"}
local function apply(vm)
  return vm.graphics.user_paint("fill")
end
return {name = "ufill", apply = apply}
