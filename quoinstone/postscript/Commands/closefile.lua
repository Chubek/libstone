-- Reference: PostScript Language Reference, third edition, `closefile` (p. 544).
{!PSCommand#apply:"closefile"}
{!PSStack:"file ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  if vm.composite_kind(s[n]) ~= "file" then return nil, "typecheck" end
  local ok, err = vm.streams.close(s[n])
  if not ok then return nil, err end
  s[n] = nil
  return true
end
return {name = "closefile", apply = apply}
