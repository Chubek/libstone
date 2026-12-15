-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/grestore/index.html sha256=daa785c92c67214b46b220b3061f4f65f5b9ccbf2ef3f10eef4817e345f33ee2
{!PSCommand#apply:"grestore"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.restore()
end
return {name = "grestore", apply = apply}
