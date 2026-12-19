-- Reference: PostScript Language Reference, third edition, yshow (p. 723), §5.1.4; guide page absent.
{!PSCommand#apply:"yshow"}
{!PSStack:"string numarray ->"}
{!PSStack:"string numstring ->"}
local function apply(vm)
  return vm.font_resources.displaced_text("y")
end
return {name = "yshow", apply = apply}
