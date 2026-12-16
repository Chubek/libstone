-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rectfill/index.html sha256=3f927ced2785d29cce72a4e8bb154f5160996d4db2f44c5c23af5b89181ceef8
{!PSCommand#apply:"rectfill"}
{!PSStack:"x y width height ->"}
{!PSStack:"rectangles ->"}
local function apply(vm)
  return vm.graphics.rect_paint("fill")
end
return {name = "rectfill", apply = apply}
