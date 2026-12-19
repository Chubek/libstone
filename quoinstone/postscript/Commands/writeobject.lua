-- Reference: PostScript Language Reference, third edition, writeobject (p. 721); guide page absent.
{!PSCommand#apply:"writeobject"}
{!PSStack:"file obj tag ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if vm.object_format == 0 then return nil, "undefined" end
  if n < 3 then return nil, "stackunderflow" end
  local file, object, tag = s[n - 2], s[n - 1], vm.scalar_value(s[n])
  if vm.composite_kind(file) ~= "file" or math.type(tag) ~= "integer" then
    return nil, "typecheck"
  end
  if tag < 0 or tag > 255 then return nil, "rangecheck" end
  if not file.writable then return nil, "invalidaccess" end
  local bytes, err = vm.encode_binary_object(object, tag)
  if not bytes then return nil, err end
  local ok, why = vm.streams.write(file, bytes)
  if not ok then return nil, why end
  s[n - 2], s[n - 1], s[n] = nil, nil, nil
  return true
end
return {name = "writeobject", apply = apply}
