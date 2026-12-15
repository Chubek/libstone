-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/brackets/index.html sha256=b3ea4a98a79902d92397b640a10dfc1bb08208faac19f5837473d2a93ee86dd1
{!PSCommand#apply:"]"}
{!PSStack:"mark any0 ... anyn_1 -> array"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  local mark = top
  while mark > 0 and vm.scalar_value(s[mark]) ~= vm.mark do mark = mark - 1 end
  if mark == 0 then return nil, "unmatchedmark" end
  local n = top - mark
  if n > vm.max_composite_length then return nil, "limitcheck" end
  local a = vm.composite_new("array", n)
  for i = 1, n do
    local value = s[mark + i]
    if not vm.composite_storable(a, value) then return nil, "invalidaccess" end
    a.data[i] = value
  end
  for i = top, mark, -1 do s[i] = nil end
  s[mark] = a
  return true
end
return {name = "]", apply = apply}
