-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/eoclip/index.html sha256=dbb59ada93c72f7f03a80d740a633ab3553e2269837c9bc4475e59fa32fb173b
{!PSCommand#apply:"eoclip"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.intersect_clip("evenodd")
end
return {name = "eoclip", apply = apply}
