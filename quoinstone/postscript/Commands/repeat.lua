-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/repeat/index.html sha256=176c367c33a1c8356f1f8dacabfa074d000eaeea58eb6d4a2d11df99e1eb4142
{!PSCommand#apply:"repeat"}
{!PSStack:"int proc ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local count, p = vm.scalar_value(s[n-1]), s[n]
  if type(count) ~= "number" or math.type(count) ~= "integer" or not vm.is_procedure(p) then return nil, "typecheck" end
  if not vm.composite_can_execute(p) then return nil, "invalidaccess" end
  if count < 0 then return nil, "rangecheck" end
  s[n], s[n-1] = nil, nil
  vm.execution[#vm.execution+1] = {kind = "loop", proc = p, count = count,
    next = function(f)
      if f.count == 0 then return nil end
      f.count = f.count - 1
      return {}
    end}
  return true
end
return {name = "repeat", apply = apply}
