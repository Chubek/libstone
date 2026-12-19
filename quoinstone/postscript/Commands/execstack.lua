-- Reference: PostScript Language Reference, third edition, execstack (p. 583), §3.4; guide page absent.
{!PSCommand#apply:"execstack"}
{!PSStack:"array -> subarray"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top == 0 then return nil, "stackunderflow" end
  local a = s[top]
  local kind = vm.composite_kind(a)
  if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
  local depth = #vm.execution
  if a.length < depth then return nil, "rangecheck" end
  if not a.writable then return nil, "invalidaccess" end
  local objects = {}
  for i = 1, depth do
    local o = vm.execution_object(i)
    if not vm.composite_storable(a, o) then return nil, "invalidaccess" end
    objects[i] = o
  end
  table.move(objects, 1, depth, a.offset + 1, a.data)
  s[top] = vm.composite_view(a, 0, depth)
  return true
end
return {name = "execstack", apply = apply}
