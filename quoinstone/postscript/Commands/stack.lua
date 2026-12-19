-- PLRM: third edition, sections 8.1 and 8.2, stack (no local guide page).
{!PSCommand#apply:"stack"}
{!PSStack:"any1 ... anyn -> any1 ... anyn"}
local function apply(vm)
  return vm.write_object_lines(1, false)
end
return {name = "stack", apply = apply}
