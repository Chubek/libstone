-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/grestoreall/index.html sha256=e65e093c3d689708fb698312e87e76f38db0f5f5bc0fea286a0ea1daf917a61f
{!PSCommand#apply:"grestoreall"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.restoreall()
end
return {name = "grestoreall", apply = apply}
