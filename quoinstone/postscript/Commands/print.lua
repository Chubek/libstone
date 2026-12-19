-- Reference: PostScript Language Reference, third edition, `print` (p. 633); guide page absent.
{!PSCommand#apply:"print"}
{!PSStack:"string ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local text = s[n]
  if vm.composite_kind(text) ~= "string" then return nil, "typecheck" end
  if not text.readable then return nil, "invalidaccess" end
  local ok, err = vm.streams.write(vm.stdout(), vm.composite_bytes(text))
  if not ok then return nil, err end
  s[n] = nil
  return true
end
return {name = "print", apply = apply}
