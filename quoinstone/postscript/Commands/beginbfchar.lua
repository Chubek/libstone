-- Reference: PostScript Language Reference, third edition, beginbfchar (p. 537), §5.11.4; guide page absent.
{!PSCommand#apply:"beginbfchar"}
{!PSStack:"n ->"}
local function apply(vm)
  return vm.composite_fonts.begin_block("bfchar")
end
return {name = "beginbfchar", apply = apply}
