-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentgray/index.html sha256=b072de4af123dd2e2c4f02d26afb0d9fb5d91730dc1881fe7e1785d438633d69
{!PSCommand#apply:"currentgray"}
{!PSStack:"-> gray"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  local gray, err = vm.graphics.gray_color()
  if gray == nil then return nil, err end
  s[n + 1] = gray
  return true
end
return {name = "currentgray", apply = apply}
