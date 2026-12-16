-- Reference: PostScript Language Reference, third edition, `setcharwidth` (p. 661).
{!PSCommand#apply:"setcharwidth"}
{!PSStack:"wx wy ->"}
local function apply(vm)
  return vm.font_resources.set_metrics(2)
end
return {name = "setcharwidth", apply = apply}
