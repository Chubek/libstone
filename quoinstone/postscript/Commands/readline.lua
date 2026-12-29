-- Reference: PostScript Language Reference, third edition, `readline` (pp. 639–640) and §3.2; guide page absent.
{!PSCommand#apply:"readline"}
{!PSStack:"file string -> substring bool"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local file, target = s[n - 1], s[n]
  if vm.composite_kind(file) ~= "file" or vm.composite_kind(target) ~= "string" then
    return nil, "typecheck"
  end
  if not file.readable or not target.writable then return nil, "invalidaccess" end
  local bytes, terminated = vm.streams.readline(file, target.length)
  if not bytes then return nil, terminated end
  for i = 1, #bytes do target.data[target.offset + i] = string.byte(bytes, i) end
  s[n - 1], s[n] = vm.composite_view(target, 0, #bytes), terminated
  return true
end
return {name = "readline", apply = apply}
