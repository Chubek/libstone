-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/strokepath/index.html sha256=1a48fda42009c8b86032ef49d8daf9dd5cbdf5d64c1e579bd1ff2457c460e33a
{!PSCommand#apply:"strokepath"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.strokepath()
end
return {name = "strokepath", apply = apply}
