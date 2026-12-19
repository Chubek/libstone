-- Reference: PostScript Language Reference, third edition, undefineresource (p. 710-711), §3.9; guide page absent.
{!PSCommand#apply:"undefineresource"}
{!PSStack:"key category ->"}
local function apply(vm)
  return vm.font_resources.operate("UndefineResource")
end
return {name = "undefineresource", apply = apply}
