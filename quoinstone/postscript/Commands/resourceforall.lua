-- Reference: PostScript Language Reference, third edition, resourceforall (p. 646-647), §3.9; guide page absent.
{!PSCommand#apply:"resourceforall"}
{!PSStack:"template proc scratch category ->"}
local function apply(vm)
  return vm.font_resources.operate("ResourceForAll")
end
return {name = "resourceforall", apply = apply}
