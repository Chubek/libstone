-- Reference: PostScript Language Reference, third edition, restore (p. 648-649), §3.7.3; guide page absent.
{!PSCommand#apply:"restore"}
{!PSStack:"save ->"}
local function apply(vm)
  local stack = vm.stack
  local n = #stack
  if n == 0 then return nil, "stackunderflow" end
  local value = stack[n]
  if vm.composite_kind(value) ~= "save" then return nil, "typecheck" end
  local ok, err = vm.save_restore.rollback(value)
  if not ok then return nil, err end
  stack[n] = nil
  return true
end
return {name = "restore", apply = apply}
