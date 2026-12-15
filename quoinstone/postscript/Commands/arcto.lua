-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/arcto/index.html sha256=958859e36f82faebbafeee6978aec46c79c2095859dcb5e05d859ce79782ac98
{!PSCommand#apply:"arcto"}
{!PSStack:"x1 y1 x2 y2 r -> xt1 yt1 xt2 yt2"}
local function apply(vm)
  return vm.graphics.tangent("arcto")
end
return {name = "arcto", apply = apply}
