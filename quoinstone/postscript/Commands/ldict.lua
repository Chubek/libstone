-- Reference: PostScript Language Reference, third edition, `<<` (p. 525).
{!PSCommand#apply:"<<"}
{!PSStack:"-> mark"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.mark
  return true
end
return {name = "<<", apply = apply}
