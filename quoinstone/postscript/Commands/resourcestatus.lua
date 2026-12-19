-- Reference: PostScript Language Reference, third edition, resourcestatus (p. 647-648), §3.9; guide page absent.
{!PSCommand#apply:"resourcestatus"}
{!PSStack:"key category -> status size true"}
{!PSStack:"key category -> false"}
local function apply(vm)
  return vm.font_resources.operate("ResourceStatus")
end
return {name = "resourcestatus", apply = apply}
