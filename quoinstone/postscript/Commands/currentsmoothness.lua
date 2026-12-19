-- Reference: PostScript Language Reference, third edition, currentsmoothness (p. 563); guide page absent.
{!PSCommand#apply:"currentsmoothness"}
{!PSStack:"-> num"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.limit and n >= vm.limit then return nil, "stackoverflow" end
  s[n + 1] = vm.graphics.current.smoothness
  return true
end
return {name = "currentsmoothness", apply = apply}
