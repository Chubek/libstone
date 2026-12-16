-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rectstroke/index.html sha256=77b9de446c22a24628af69373193e0c9b28cb26f785fe83444c9396875e817cc
{!PSCommand#apply:"rectstroke"}
{!PSStack:"x y width height ->"}
{!PSStack:"rectangles ->"}
{!PSStack:"x y width height matrix ->"}
{!PSStack:"rectangles matrix ->"}
local function apply(vm)
  return vm.graphics.rect_paint("stroke")
end
return {name = "rectstroke", apply = apply}
