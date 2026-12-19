-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/xyshow/index.html sha256=9300b6e00937edb595772763b26cdb9eef551d076c6709e9f005ca76bc312cb0
{!PSCommand#apply:"xyshow"}
{!PSStack:"string numarray ->"}
{!PSStack:"string numstring ->"}
local function apply(vm)
  return vm.font_resources.displaced_text("xy")
end
return {name = "xyshow", apply = apply}
