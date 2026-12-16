-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setcolor/index.html sha256=7f3def244c54447132603877417d10aff92d1ba441ef0e7cb251b6717379ac73
{!PSCommand#apply:"setcolor"}
{!PSStack:"components ->"}
{!PSStack:"pattern ->"}
{!PSStack:"components pattern ->"}
local function apply(vm)
  return vm.graphics.set_color()
end
return {name = "setcolor", apply = apply}
