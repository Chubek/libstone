-- Reference: PostScript Language Reference, third edition, flattenpath (p. 593-594); guide page absent.
{!PSCommand#apply:"flattenpath"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.flattenpath()
end
return {name = "flattenpath", apply = apply}
