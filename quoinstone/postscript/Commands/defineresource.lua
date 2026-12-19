-- Reference: PostScript Language Reference, third edition, defineresource (p. 570-571), §3.9; guide page absent.
{!PSCommand#apply:"defineresource"}
{!PSStack:"key instance category -> instance"}
local function apply(vm)
  return vm.font_resources.operate("DefineResource")
end
return {name = "defineresource", apply = apply}
