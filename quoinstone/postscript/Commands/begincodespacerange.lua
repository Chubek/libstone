-- Reference: PostScript Language Reference, third edition, begincodespacerange (p. 537), §5.11.4; guide page absent.
{!PSCommand#apply:"begincodespacerange"}
{!PSStack:"n ->"}
local function apply(vm)
  return vm.composite_fonts.begin_block("codespace")
end
return {name = "begincodespacerange", apply = apply}
