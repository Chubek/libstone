-- Reference: PostScript Language Reference, third edition, `flush` (p. 594); guide page absent.
{!PSCommand#apply:"flush"}
{!PSStack:" -> "}
local function apply(vm)
  return vm.streams.flush(vm.stdout())
end
return {name = "flush", apply = apply}
