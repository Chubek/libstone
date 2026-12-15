-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/cleartomark/index.html sha256=d6026c53cf165ab961d989c6d6fdef12ac7d86f5c7fa15a0a093b09e7bedb4bb
{!PSCommand#apply:"cleartomark"}
{!PSStack:"mark any1 ... anyn -> --"}
local function apply(vm)
  local s = vm.stack
  local i = #s
  while i > 0 and vm.scalar_value(s[i]) ~= vm.mark do i = i - 1 end
  if i == 0 then return nil, "unmatchedmark" end
  for j = #s, i, -1 do s[j] = nil end
  return true
end
return {name = "cleartomark", apply = apply}
