-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/fill/index.html sha256=da4651d09ab7b3da060e4d04f29b81d2d7d58cfc67f99faaf182b2994ce317a0
{!PSCommand#apply:"fill"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.paint("fill")
end
return {name = "fill", apply = apply}
