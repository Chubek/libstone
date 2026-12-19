-- PLRM: third edition, sections 8.1 and 8.2, pstack (no local guide page).
{!PSCommand#apply:"pstack"}
{!PSStack:"any1 ... anyn -> any1 ... anyn"}
local function apply(vm)
  return vm.write_object_lines(1, true)
end
return {name = "pstack", apply = apply}
