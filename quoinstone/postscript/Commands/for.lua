-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/for/index.html sha256=eba72e805dc33aa0e8034fc28fedf09b71102de3fe4e274ca37b88532ead8a15
{!PSCommand#apply:"for"}
{!PSStack:"initial increment limit proc ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 4 then return nil, "stackunderflow" end
  local first, step, last, p = vm.scalar_value(s[n-3]), vm.scalar_value(s[n-2]), vm.scalar_value(s[n-1]), s[n]
  if type(first) ~= "number" or type(step) ~= "number" or type(last) ~= "number" or not vm.is_procedure(p) then return nil, "typecheck" end
  if not vm.composite_can_execute(p) then return nil, "invalidaccess" end
  if math.type(first) ~= "integer" or math.type(step) ~= "integer" or math.type(last) ~= "integer" then
    first, step, last = first + 0.0, step + 0.0, last + 0.0
  end
  s[n], s[n-1], s[n-2], s[n-3] = nil, nil, nil, nil
  vm.execution[#vm.execution+1] = {kind = "loop", proc = p, value = first, step = step, last = last,
    next = function(f)
      if f.done then return nil end
      if (f.step >= 0 and f.value > f.last) or (f.step < 0 and f.value < f.last) then return nil end
      local value = f.value
      if math.type(f.value) == "integer" and math.type(f.step) == "integer" and
         ((f.step > 0 and f.value > math.maxinteger - f.step) or
          (f.step < 0 and f.value < math.mininteger - f.step)) then
        f.done = true
      else f.value = f.value + f.step end
      return {value}
    end}
  return true
end
return {name = "for", apply = apply}
