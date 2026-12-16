-- Reference: PostScript Language Reference, third edition, `setcachedevice` (p. 659).
{!PSCommand#apply:"setcachedevice"}
{!PSStack:"wx wy llx lly urx ury ->"}
local function apply(vm)
  return vm.font_resources.set_metrics(6)
end
return {name = "setcachedevice", apply = apply}
