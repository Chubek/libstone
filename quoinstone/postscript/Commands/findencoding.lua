-- Reference: PostScript Language Reference, third edition, findencoding (p. 591), §§3.9 and 5.3; guide page absent.
{!PSCommand#apply:"findencoding"}
{!PSStack:"key -> array"}
local function apply(vm)
  return vm.font_resources.operate("FindResource", "Encoding")
end
return {name = "findencoding", apply = apply}
