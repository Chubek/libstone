-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/shfill/index.html sha256=a6677ae1afd0dafa2415d567e4ea9d37d81fc20eeea505aa1a6921c0b375ee44
{!PSCommand#apply:"shfill"}
{!PSStack:"shading ->"}
local function apply(vm)
  return vm.graphics.shfill()
end
return {name = "shfill", apply = apply}
