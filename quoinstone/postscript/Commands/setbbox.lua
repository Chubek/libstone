-- Reference: PostScript Language Reference, third edition, setbbox (p. 657-658), §4.6; guide page absent.
{!PSCommand#apply:"setbbox"}
{!PSStack:"llx lly urx ury ->"}
local function apply(vm)
  return vm.graphics.setbbox()
end
return {name = "setbbox", apply = apply}
