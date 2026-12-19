-- Reference: PostScript Language Reference, third edition, currentflat (p. 556); guide page absent.
{!PSCommand#apply:"currentflat"}
{!PSStack:"-> num"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.graphics.current.flatness
  return true
end
return {name = "currentflat", apply = apply}
