-- Reference: PostScript Language Reference, third edition, begincmap (p. 537), §5.11.4; guide page absent.
{!PSCommand#apply:"begincmap"}
{!PSStack:"->"}
local function apply(vm)
  return vm.composite_fonts.begin_cmap()
end
return {name = "begincmap", apply = apply}
