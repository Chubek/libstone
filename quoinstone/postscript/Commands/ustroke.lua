-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ustroke/index.html sha256=7bc2d268264625a6e473675221d974e78cf376c9b358f116857d86b2b278acf5
{!PSCommand#apply:"ustroke"}
{!PSStack:"userpath ->"}
{!PSStack:"userpath matrix ->"}
local function apply(vm)
  return vm.graphics.user_paint("stroke")
end
return {name = "ustroke", apply = apply}
