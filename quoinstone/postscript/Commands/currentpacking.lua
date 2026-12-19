-- Adobe PostScript Language Reference, third edition, §8.2, p. 560.
{!PSCommand#apply:"currentpacking"}
{!PSStack:"-> bool"}
local function apply(vm)
  local stack = vm.stack
  if #stack >= vm.limit then return nil, "stackoverflow" end
  stack[#stack + 1] = vm.packing
  return true
end
return {name = "currentpacking", apply = apply}
