-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/brackets/index.html sha256=b3ea4a98a79902d92397b640a10dfc1bb08208faac19f5837473d2a93ee86dd1
{!PSCommand#apply:"["}
{!PSStack:"-- -> mark"}
local function apply(vm)
  local s = vm.stack
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = vm.mark
  return true
end
return {name = "[", apply = apply}
