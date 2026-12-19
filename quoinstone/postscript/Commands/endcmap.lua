-- Reference: PostScript Language Reference, third edition, endcmap (p. 578), §5.11.4; guide page absent.
{!PSCommand#apply:"endcmap"}
{!PSStack:"->"}
local function apply(vm)
  return vm.composite_fonts.end_cmap()
end
return {name = "endcmap", apply = apply}
