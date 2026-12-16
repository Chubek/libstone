-- Reference: PostScript Language Reference, third edition, `writestring` (p. 721).
{!PSCommand#apply:"writestring"}
{!PSStack:"file string ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local file, text = s[n - 1], s[n]
  if vm.composite_kind(file) ~= "file" or vm.composite_kind(text) ~= "string" then
    return nil, "typecheck"
  end
  if not text.readable then return nil, "invalidaccess" end
  local ok, err = vm.streams.write(file, vm.composite_bytes(text))
  if not ok then return nil, err end
  s[n - 1], s[n] = nil, nil
  return true
end
return {name = "writestring", apply = apply}
