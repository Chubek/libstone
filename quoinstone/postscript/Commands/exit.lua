-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/exit/index.html sha256=9f5bb743eff629272afb7fb5c03c1ce07984b30608319c68f05b5b8936897084
{!PSCommand#apply:"exit"}
{!PSStack:" ->"}
local function apply(vm)
  return vm.unwind("loop")
end
return {name = "exit", apply = apply}
