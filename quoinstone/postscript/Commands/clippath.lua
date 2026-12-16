-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/clippath/index.html sha256=e6b7da20507bf9de6b43773d9a4411baa9f7830b8b6b4d1f6031fdc78e03917f
{!PSCommand#apply:"clippath"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.clippath()
end
return {name = "clippath", apply = apply}
