-- Reference: PostScript Language Reference, third edition, `flushfile` (pp. 594–595).
{!PSCommand#apply:"flushfile"}
{!PSStack:"file ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  if vm.composite_kind(s[n]) ~= "file" then return nil, "typecheck" end
  local ok, err = vm.streams.flush(s[n])
  if not ok then return nil, err end
  s[n] = nil
  return true
end
return {name = "flushfile", apply = apply}
