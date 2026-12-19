-- Reference: PostScript Language Reference, third edition, currentobjectformat (p. 560); guide page absent.
{!PSCommand#apply:"currentobjectformat"}
{!PSStack:"-> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.object_format
  return true
end
return {name = "currentobjectformat", apply = apply}
