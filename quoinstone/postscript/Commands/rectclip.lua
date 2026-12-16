-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rectclip/index.html sha256=398a8085197a7e7aa80e0c681149ed4a155e24ec449ec3bdd8546ca34c56214e
{!PSCommand#apply:"rectclip"}
{!PSStack:"x y width height ->"}
{!PSStack:"rectangles ->"}
local function apply(vm)
  return vm.graphics.rect_clip()
end
return {name = "rectclip", apply = apply}
