-- Reference: PostScript Language Reference, third edition, pathforall (p. 632-633); guide page absent.
{!PSCommand#apply:"pathforall"}
{!PSStack:"move line curve close ->"}
local function apply(vm)
  return vm.graphics.pathforall()
end
return {name = "pathforall", apply = apply}
