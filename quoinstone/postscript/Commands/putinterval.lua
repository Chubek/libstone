-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/putinterval/index.html sha256=502869d3e4b45d18907df3244e320bbc1b4040b0f2cb4edecc8bd640f62d232b
{!PSCommand#apply:"putinterval"}
{!PSStack:"array index array ->"}
{!PSStack:"array index packedarray ->"}
{!PSStack:"string index string ->"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 3 then return nil, "stackunderflow" end
  local dst, start, src = s[top - 2], s[top - 1], s[top]
  start = vm.scalar_value(start)
  local dk, sk = vm.composite_kind(dst), vm.composite_kind(src)
  if math.type(start) ~= "integer" or
     not (((dk == "array" or dk == "packedarray") and (sk == "array" or sk == "packedarray")) or
          (dk == "string" and sk == "string")) then return nil, "typecheck" end
  if not dst.writable or not src.readable then return nil, "invalidaccess" end
  if start < 0 or start > dst.length or src.length > dst.length - start then
    return nil, "rangecheck"
  end
  local copy = {}
  for i = 1, src.length do
    local v = src.data[src.offset + i]
    if not vm.composite_storable(dst, v) then return nil, "invalidaccess" end
    copy[i] = v
  end
  for i = 1, src.length do dst.data[dst.offset + start + i] = copy[i] end
  s[top - 2], s[top - 1], s[top] = nil, nil, nil
  return true
end
return {name = "putinterval", apply = apply}
