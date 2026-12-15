-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/clip/index.html sha256=e5394a7602627788088b200fd5ae896ba7fa0c3c11548765415e9da5ac4301f0
{!PSCommand#apply:"clip"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.intersect_clip("nonzero")
end
return {name = "clip", apply = apply}
