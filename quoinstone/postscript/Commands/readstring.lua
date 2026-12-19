-- Reference: PostScript Language Reference, third edition, `readstring` (p. 641).
{!PSCommand#apply:"readstring"}
{!PSStack:"file string -> substring bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local file, target = s[n - 1], s[n]
  if vm.composite_kind(file) ~= "file" or vm.composite_kind(target) ~= "string" then
    return nil, "typecheck"
  end
  if not file.readable or not target.writable then return nil, "invalidaccess" end
  if target.length == 0 then return nil, "rangecheck" end
  local bytes, err = vm.streams.read(file, target.length)
  if not bytes then return nil, err end
  local length = #bytes
  for i = 1, length do target.data[target.offset + i] = string.byte(bytes, i) end
  s[n - 1] = vm.composite_view(target, 0, length)
  s[n] = length == target.length
  return true
end
return {name = "readstring", apply = apply}
