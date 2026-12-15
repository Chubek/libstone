-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/copy/index.html sha256=4bafb293d881ec31532c9db7d0a50bc29de1c5d7c41e482b53594277af8dc648
{!PSCommand#apply:"copy"}
{!PSStack:"any1 ... anyn n -> any1 ... anyn any1 ... anyn"}
{!PSStack:"array1 array2 -> subarray2"}
{!PSStack:"packedarray1 array2 -> subarray2"}
{!PSStack:"string1 string2 -> substring2"}
{!PSStack:"dict1 dict2 -> dict2"}
{!PSStack:"gstate1 gstate2 -> gstate2"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 1 then return nil, "stackunderflow" end
  local dst = s[top]
  local scalar = vm.scalar_value(dst)
  if math.type(scalar) == "integer" then
    local n = scalar
    if n < 0 then return nil, "rangecheck" end
    if n > top - 1 then return nil, "stackunderflow" end
    if vm.limit and n > vm.limit - (top - 1) then return nil, "stackoverflow" end
    s[top] = nil
    for i = 1, n do s[top - 1 + i] = s[top - n - 1 + i] end
    return true
  end
  local dk = vm.composite_kind(dst)
  if dk ~= "array" and dk ~= "string" and dk ~= "dict" and dk ~= "gstate" then
    return nil, "typecheck"
  end
  if top < 2 then return nil, "stackunderflow" end
  local src = s[top - 1]
  local sk = vm.composite_kind(src)
  if not (sk == dk or (sk == "packedarray" and dk == "array")) then
    return nil, "typecheck"
  end
  if dk == "gstate" then
    local state, err = vm.graphics.copy_snapshot(src.data[1], dst.global)
    if not state then return nil, err end
    dst.data[1] = state
    s[top - 1], s[top] = dst, nil
    return true
  end
  if not src.readable or not dst.writable then return nil, "invalidaccess" end
  if dk == "dict" then
    local additions = 0
    for i = 1, #src.data do
      local entry = src.data[i]
      if not vm.composite_storable(dst, entry.key) or
         not vm.composite_storable(dst, entry.value) then return nil, "invalidaccess" end
      if not vm.dictionary_index(dst, entry.key) then additions = additions + 1 end
    end
    if #dst.data + additions > vm.max_composite_length then return nil, "limitcheck" end
    local entries = {}
    for i = 1, #src.data do entries[i] = src.data[i] end
    for i = 1, #entries do
      local entry = entries[i]
      vm.dictionary_put(dst, entry.key, entry.value)
    end
    s[top - 1], s[top] = dst, nil
    return true
  end
  if src.length > dst.length then return nil, "rangecheck" end
  local values = {}
  for i = 1, src.length do
    local value = src.data[src.offset + i]
    if not vm.composite_storable(dst, value) then return nil, "invalidaccess" end
    values[i] = value
  end
  for i = 1, src.length do dst.data[dst.offset + i] = values[i] end
  s[top - 1], s[top] = vm.composite_view(dst, 0, src.length), nil
  return true
end
return {name = "copy", apply = apply}
