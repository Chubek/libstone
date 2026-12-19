-- Reference: PostScript Language Reference, third edition, xshow (p. 722), §5.1.4; guide page absent.
{!PSCommand#apply:"xshow"}
{!PSStack:"string numarray ->"}
{!PSStack:"string numstring ->"}
local function apply(vm)
  return vm.font_resources.displaced_text("x")
end
return {name = "xshow", apply = apply}
