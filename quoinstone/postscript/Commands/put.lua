-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/put/index.html sha256=83d971ae2f3e4c9d2e22a5e3d723f3a85cea23ca719068346247bfa0f5f115be
{!PSCommand#apply:"put"}
{!PSStack:"array index any ->"}
{!PSStack:"dict key any ->"}
{!PSStack:"string index int ->"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 3 then return nil, "stackunderflow" end
  local obj, key, value = s[top - 2], s[top - 1], s[top]
  local kind = vm.composite_kind(obj)
  if kind == "dict" then
    if not obj.writable then return nil, "invalidaccess" end
    local normalized, err = vm.dictionary_key(vm.scalar_value(key))
    if err then return nil, err end
    local ok
    ok, err = vm.dictionary_put(obj, normalized, value)
    if not ok then return nil, err end
  else
    if kind ~= "array" and kind ~= "packedarray" and kind ~= "string" then
      return nil, "typecheck"
    end
    if not obj.writable then return nil, "invalidaccess" end
    key = vm.scalar_value(key)
    if kind == "string" then value = vm.scalar_value(value) end
    if math.type(key) ~= "integer" or
       (kind == "string" and math.type(value) ~= "integer") then return nil, "typecheck" end
    if key < 0 or key >= obj.length then return nil, "rangecheck" end
    if kind == "string" and (value < 0 or value > 255) then return nil, "rangecheck" end
    if not vm.composite_storable(obj, value) then return nil, "invalidaccess" end
    obj.data[obj.offset + key + 1] = value
  end
  s[top - 2], s[top - 1], s[top] = nil, nil, nil
  return true
end
return {name = "put", apply = apply}
