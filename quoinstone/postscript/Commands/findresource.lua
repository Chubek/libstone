-- Reference: PostScript Language Reference, third edition, findresource (p. 592-593), §3.9; guide page absent.
{!PSCommand#apply:"findresource"}
{!PSStack:"key category -> instance"}
local function apply(vm)
  return vm.font_resources.operate("FindResource")
end
return {name = "findresource", apply = apply}
