-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/gsave/index.html sha256=9a4f967fd96a287f1d2fe89c4b7f5ae544530c5d95205f23c77bc2de636e8800
{!PSCommand#apply:"gsave"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.save()
end
return {name = "gsave", apply = apply}
