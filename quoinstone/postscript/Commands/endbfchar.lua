-- Reference: PostScript Language Reference, third edition, endbfchar (p. 577), §5.11.4; guide page absent.
{!PSCommand#apply:"endbfchar"}
{!PSStack:"srccode1 dstcode1|dstname1 ... srccoden dstcoden|dstnamen ->"}
local function apply(vm)
  return vm.composite_fonts.end_block("bfchar")
end
return {name = "endbfchar", apply = apply}
