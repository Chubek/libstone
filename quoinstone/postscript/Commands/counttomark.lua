-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/counttomark/index.html sha256=81a4803f51a8a31afc8f2b517412ea58b9e0a61a71019435218e238bb47d4092
{!PSCommand#apply:"counttomark"}
{!PSStack:"mark any1 ... anyn -> mark any1 ... anyn n"}
local function apply(vm)
  local s = vm.stack
  local n = #s
  local i = n
  while i > 0 and vm.scalar_value(s[i]) ~= vm.mark do i = i - 1 end
  if i == 0 then return nil, "unmatchedmark" end
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = n - i
  return true
end
return {name = "counttomark", apply = apply}
