-- Reference: PostScript Language Reference, third edition, save (p. 653), §3.7.3; guide page absent.
{!PSCommand#apply:"save"}
{!PSStack:"-> save"}
local function apply(vm)
  local stack = vm.stack
  local n = #stack
  if n >= vm.limit then return nil, "stackoverflow" end
  local value, err = vm.save_restore.capture()
  if not value then return nil, err end
  stack[n + 1] = value
  return true
end
return {name = "save", apply = apply}
