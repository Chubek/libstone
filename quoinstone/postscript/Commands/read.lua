-- Reference: PostScript Language Reference, third edition, `read` (p. 639); guide page absent.
{!PSCommand#apply:"read"}
{!PSStack:"file -> int true"}
{!PSStack:"file -> false"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local file = s[n]
  if vm.composite_kind(file) ~= "file" then return nil, "typecheck" end
  if not file.readable then return nil, "invalidaccess" end
  if vm.limit and n >= vm.limit then
    -- EOF replaces the operand in place. If there is a byte, leave it unread.
    local byte, err = vm.streams.peek_byte(file)
    if err then return nil, err end
    if byte then return nil, "stackoverflow" end
    s[n] = false
    return true
  end
  local bytes, err = vm.streams.read(file, 1)
  if not bytes then return nil, err end
  if #bytes == 0 then
    s[n] = false
  else
    s[n], s[n + 1] = string.byte(bytes, 1), true
  end
  return true
end
return {name = "read", apply = apply}
