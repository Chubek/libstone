-- PLRM: third edition, sections 8.1 and 8.2, == (no local guide page).
{!PSCommand#apply:"=="}
{!PSStack:"any ->"}
local function apply(vm)
  local n = #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local ok, err = vm.write_object_lines(n, true)
  if not ok then return nil, err end
  vm.stack[n] = nil
  return true
end
return {name = "==", apply = apply}
