-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentlinecap/index.html sha256=49cfa0c8d64b4a3527ed4a30ee8ee65feb9bf568feca9e7fd55e3b0b8bd01da9
{!PSCommand#apply:"currentlinecap"}
{!PSStack:"-> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.graphics.current.linecap
  return true
end
return {name = "currentlinecap", apply = apply}
