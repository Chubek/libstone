-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/true/index.html sha256=fc3b650f339b012e0ccb2664e4e13c483b7711dc800a360456a69b2c8205ed0f
{!PSCommand#apply:"true"}
{!PSStack:"-- -> true"}
local function apply(vm)
  local s = vm.stack
  if vm.limit and #s >= vm.limit then return nil, "stackoverflow" end
  s[#s + 1] = true
  return true
end
return {name = "true", apply = apply}
