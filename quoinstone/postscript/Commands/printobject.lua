-- Reference: PostScript Language Reference, third edition, `printobject` (p. 634); guide page absent.
{!PSCommand#apply:"printobject"}
{!PSStack:"obj tag ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.object_format == 0 then return nil, "undefined" end
  if n < 2 then return nil, "stackunderflow" end
  local tag = vm.scalar_value(s[n])
  if math.type(tag) ~= "integer" then return nil, "typecheck" end
  if tag < 0 or tag > 255 then return nil, "rangecheck" end
  local bytes, err = vm.encode_binary_object(s[n - 1], tag)
  if not bytes then return nil, err end
  local ok, why = vm.streams.write(vm.stdout(), bytes)
  if not ok then return nil, why end
  s[n - 1], s[n] = nil, nil
  return true
end
return {name = "printobject", apply = apply}
