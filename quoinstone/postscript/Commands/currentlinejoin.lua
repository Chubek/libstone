-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentlinejoin/index.html sha256=1e8f89802e7fcd0017e341d27466f3a72812774392bb2051deb005c3917eaf32
{!PSCommand#apply:"currentlinejoin"}
{!PSStack:"-> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.graphics.current.linejoin
  return true
end
return {name = "currentlinejoin", apply = apply}
