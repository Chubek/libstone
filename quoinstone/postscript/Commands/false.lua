-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/false/index.html sha256=ce6a44266f83fc488821c7961282a319025bf9ff2d5b92596620f8da9ed78b9e
{!PSCommand#apply:"false"}
{!PSStack:"-- -> false"}
local function apply(vm)
  local s = vm.stack
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = false
  return true
end
return {name = "false", apply = apply}
