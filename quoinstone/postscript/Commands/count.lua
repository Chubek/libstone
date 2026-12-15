-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/count/index.html sha256=480462fcbc6e9b421e8236ad87b301219fd5ec3c180e3b9f2d86b7b6dcd872f0
{!PSCommand#apply:"count"}
{!PSStack:"any1 ... anyn -> any1 ... anyn n"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = n
  return true
end
return {name = "count", apply = apply}
