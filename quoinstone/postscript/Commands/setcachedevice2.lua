-- Reference: PostScript Language Reference, third edition, setcachedevice2 (pp. 659–660), §§5.4 and 5.7.1; guide page absent.
{!PSCommand#apply:"setcachedevice2"}
{!PSStack:"w0x w0y llx lly urx ury w1x w1y vx vy ->"}
local function apply(vm)
  return vm.font_resources.set_metrics(10)
end
return {name = "setcachedevice2", apply = apply}
