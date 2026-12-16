-- Reference: PostScript Language Reference, third edition, `>>` (p. 525).
{!PSCommand#apply:">>"}
{!PSStack:"mark key1 value1 ... keyn valuen -> dict"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  local mark = top
  while mark > 0 and vm.scalar_value(s[mark]) ~= vm.mark do mark = mark - 1 end
  if mark == 0 then return nil, "unmatchedmark" end
  local count = top - mark
  if count % 2 ~= 0 then return nil, "rangecheck" end
  if count // 2 > vm.max_composite_length then return nil, "limitcheck" end
  local dict = vm.dictionary_new(count // 2)
  for i = top - 1, mark + 1, -2 do
    local key, err = vm.dictionary_key(s[i])
    if err then return nil, err end
    local ok
    ok, err = vm.dictionary_put(dict, key, s[i + 1])
    if not ok then return nil, err end
  end
  for i = top, mark + 1, -1 do s[i] = nil end
  s[mark] = dict
  return true
end
return {name = ">>", apply = apply}
