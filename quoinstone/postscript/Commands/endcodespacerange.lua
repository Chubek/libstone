-- Reference: PostScript Language Reference, third edition, endcodespacerange (p. 578), §5.11.4; guide page absent.
{!PSCommand#apply:"endcodespacerange"}
{!PSStack:"srccodelo1 srccodehi1 ... srccodelon srccodehin ->"}
local function apply(vm)
  return vm.composite_fonts.end_block("codespace")
end
return {name = "endcodespacerange", apply = apply}
