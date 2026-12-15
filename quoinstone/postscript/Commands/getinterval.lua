-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/getinterval/index.html sha256=af9128f622de83638d736072a60eb94448deb42484deeab23804f0661ae3f6a8
{!PSCommand#apply:"getinterval"}
{!PSStack:"array index count -> subarray"}
{!PSStack:"packedarray index count -> subarray"}
{!PSStack:"string index count -> substring"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 3 then return nil, "stackunderflow" end
  local a, start, count = s[top - 2], s[top - 1], s[top]
  start, count = vm.scalar_value(start), vm.scalar_value(count)
  local kind = vm.composite_kind(a)
  if (kind ~= "array" and kind ~= "packedarray" and kind ~= "string")
      or math.type(start) ~= "integer" or math.type(count) ~= "integer" then
    return nil, "typecheck"
  end
  if not a.readable then return nil, "invalidaccess" end
  if start < 0 or count < 0 or start > a.length or count > a.length - start then
    return nil, "rangecheck"
  end
  s[top - 2] = vm.composite_view(a, start, count)
  s[top - 1], s[top] = nil, nil
  return true
end
return {name = "getinterval", apply = apply}
