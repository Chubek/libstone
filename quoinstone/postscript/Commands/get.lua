-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/get/index.html sha256=24b814bc0a143ee7978d4609be2d5c222ce8b23ac93eda5168a2578805267f26
{!PSCommand#apply:"get"}
{!PSStack:"array index -> any"}
{!PSStack:"packedarray index -> any"}
{!PSStack:"string index -> int"}
{!PSStack:"dict key -> any"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 2 then return nil, "stackunderflow" end
  local obj, key = s[top - 1], s[top]
  local kind = vm.composite_kind(obj)
  if kind == "dict" then
    if not obj.readable then return nil, "invalidaccess" end
    local normalized, err = vm.dictionary_key(vm.scalar_value(key))
    if err then return nil, err end
    local index = vm.dictionary_index(obj, normalized)
    if not index then return nil, "undefined" end
    s[top - 1], s[top] = obj.data[index].value, nil
    return true
  end
  if kind ~= "array" and kind ~= "packedarray" and kind ~= "string" then
    return nil, "typecheck"
  end
  key = vm.scalar_value(key)
  if math.type(key) ~= "integer" then return nil, "typecheck" end
  if not obj.readable then return nil, "invalidaccess" end
  if key < 0 or key >= obj.length then return nil, "rangecheck" end
  s[top - 1], s[top] = obj.data[obj.offset + key + 1], nil
  return true
end
return {name = "get", apply = apply}
