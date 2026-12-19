-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/forall/index.html sha256=f8ecd8e73c4b4a63c9ae052620d7df179f42bbd079c561208651e0f1d8150580
{!PSCommand#apply:"forall"}
{!PSStack:"array proc ->"}
{!PSStack:"string proc ->"}
{!PSStack:"dict proc ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local o, p = s[n-1], s[n]
  local k = vm.composite_kind(o)
  if (k ~= "array" and k ~= "packedarray" and k ~= "string" and k ~= "dict") or not vm.is_procedure(p) then return nil, "typecheck" end
  if not o.readable or not vm.composite_can_execute(p) then return nil, "invalidaccess" end
  s[n], s[n-1] = nil, nil
  vm.execution[#vm.execution+1] = {kind = "loop", proc = p, object = o, index = 1, dict = k == "dict",
    next = function(f)
      local length = f.object.length
      if f.dict then length = #f.object.data end
      if f.index > length then return nil end
      local v = f.object.data[f.object.offset + f.index]
      f.index = f.index + 1
      if f.dict then return {v.key, v.value} end
      return {v}
    end}
  return true
end
return {name = "forall", apply = apply}
