-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentglobal/index.html sha256=ed522452ca3a792447a29f23c46e302aa8642d577b40ede1b7617a405f51fe19
{!PSCommand#apply:"currentglobal"}
{!PSStack:"-- -> bool"}
local function apply(vm)
  local s = vm.stack
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = vm.currentglobal
  return true
end
return {name = "currentglobal", apply = apply}
