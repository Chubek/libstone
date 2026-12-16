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
  if not target.writable then return nil, "invalidaccess" end
  local bytes, pos = vm.streams.input(file)
  if not bytes then return nil, pos end
  local length = math.min(target.length, #bytes - pos + 1)
  for i = 1, length do target.data[target.offset + i] = string.byte(bytes, pos + i - 1) end
  file.data.pos = pos + length
  s[n - 1] = vm.composite_view(target, 0, length)
  s[n] = length == target.length
  return true
end
return {name = "readstring", apply = apply}
