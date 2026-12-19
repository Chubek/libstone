-- Adobe PostScript Language Reference, third edition, §§3.12.1 and 8.2, pp. 538–539.
local function procedure_kind(vm, object)
  local kind = vm.composite_kind(object)
  if (kind == "array" or kind == "packedarray") and object.executable then
    return kind
  end
end

local function make_readonly(vm, procedure, parent, slot)
  if parent and procedure.writable then
    local view = vm.composite_copy(procedure)
    view.writable = false
    parent[slot] = view
  end
end

{!PSCommand#apply:"bind"}
{!PSStack:"proc -> proc"}
local function apply(vm)
  local stack, depth = vm.stack, #vm.stack
  if depth == 0 then return nil, "stackunderflow" end
  local procedure = stack[depth]
  local kind = procedure_kind(vm, procedure)
  if not kind then return nil, "typecheck" end
  if kind == "array" and not procedure.writable then return true end

  -- Keep the walk off the Lua call stack, and visit each executable view at
  -- most once: guest arrays can contain themselves or overlapping intervals.
  local visited = {[procedure] = true}
  local frames = {{procedure = procedure, index = 1}}
  while #frames > 0 do
    local frame = frames[#frames]
    local proc, index = frame.procedure, frame.index
    if index > proc.length then
      make_readonly(vm, proc, frame.parent, frame.slot)
      frames[#frames] = nil
    else
      local slot = proc.offset + index
      local item = proc.data[slot]
      frame.index = index + 1
      if vm.name_executable(item) then
        local dict, entry = vm.dictionary_find(vm.name_text(item))
        if dict then
          local value = dict.data[entry].value
          if vm.operator_is(value) or vm.operator_is_literal(value) then
            proc.data[slot] = value
          end
        end
      else
        local nested_kind = procedure_kind(vm, item)
        if nested_kind == "packedarray" or (nested_kind == "array" and item.writable) then
          if visited[item] then
            make_readonly(vm, item, proc.data, slot)
          else
            visited[item] = true
            frames[#frames + 1] = {
              procedure = item, index = 1, parent = proc.data, slot = slot
            }
          end
        end
      end
    end
  end
  return true
end
return {name = "bind", apply = apply}
