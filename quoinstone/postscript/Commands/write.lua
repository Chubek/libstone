-- Reference: PostScript Language Reference, third edition, `write` (p. 720); guide page absent.
{!PSCommand#apply:"write"}
{!PSStack:"file int ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local file, byte = s[n - 1], vm.scalar_value(s[n])
  if vm.composite_kind(file) ~= "file" or math.type(byte) ~= "integer" then
    return nil, "typecheck"
  end
  local ok, err = vm.streams.write(file, string.char(byte % 256))
  if not ok then return nil, err end
  s[n - 1], s[n] = nil, nil
  return true
end
return {name = "write", apply = apply}
