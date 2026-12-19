-- Reference: PostScript Language Reference, third edition, initclip (p. 611); guide page absent.
{!PSCommand#apply:"initclip"}
{!PSStack:"->"}
local function apply(vm)
  return vm.graphics.initclip()
end
return {name = "initclip", apply = apply}
