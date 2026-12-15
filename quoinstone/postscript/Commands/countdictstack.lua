-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/countdictstack/index.html sha256=9de430a1d5ec56c3de80583b20257d3c6a561e5f81f414a3622d9ebfb917ef86
{!PSCommand#apply:"countdictstack"}
{!PSStack:" -> int"}
local function apply(vm)
  local s = vm.stack
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = #vm.dictionaries
  return true
end
return {name = "countdictstack", apply = apply}
