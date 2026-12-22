-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setdash/index.html sha256=ffd3e3b1f1455059ce83139cfc46acc6c60ec0ca20953b1a764f553927411fe4
{!PSCommand#apply:"setdash"}
{!PSStack:"array offset ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, offset = s[n - 1], s[n]
  if vm.scalar_value then offset = vm.scalar_value(offset) end
  local kind = vm.composite_kind(a)
  if (kind ~= "array" and kind ~= "packedarray") or type(offset) ~= "number" then
    return nil, "typecheck"
  end
  if not a.readable then return nil, "invalidaccess" end
  if offset - offset ~= 0 then return nil, "rangecheck" end
  if a.length > (vm.graphics.dash_limit or 65535) then return nil, "limitcheck" end
  local values, positive = {}, false
  for i = 1, a.length do
    local x = a.data[a.offset + i]
    if vm.scalar_value then x = vm.scalar_value(x) end
    if type(x) ~= "number" then return nil, "typecheck" end
    if x < 0 or x - x ~= 0 then return nil, "rangecheck" end
    if x > 0 then positive = true end
    values[i] = x * 1.0
  end
  if a.length > 0 and not positive then return nil, "rangecheck" end
  -- currentdash returns the original array; the pen uses the values installed
  -- by setdash, even if the caller subsequently modifies that array.
  vm.graphics.current.dash = a
  vm.graphics.current.dash_values = values
  vm.graphics.current.dash_offset = offset
  s[n - 1], s[n] = nil, nil
  return true
end
return {name = "setdash", apply = apply}
