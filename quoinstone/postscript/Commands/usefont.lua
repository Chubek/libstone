-- Reference: PostScript Language Reference, third edition, usefont (p. 713), §5.11.4; guide page absent.
{!PSCommand#apply:"usefont"}
{!PSStack:"fontnum ->"}
local function apply(vm)
  return vm.composite_fonts.use_font()
end
return {name = "usefont", apply = apply}
